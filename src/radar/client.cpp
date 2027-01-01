/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "network/discovery.hpp"
#include "client.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <numbers>
#ifdef HELM_RADAR_NETWORK
#include <curl/curl.h>
#include <cstdlib>
#endif

namespace helm::radar {
namespace {
// Clients for the second split channel can be destroyed and recreated.
std::atomic_uint64_t generation{};
constexpr auto pauseTime = 8ms;
struct Disconnected {
    long status{};
};
#ifdef HELM_RADAR_NETWORK
struct Transport {
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle{curl_easy_init(), curl_easy_cleanup};
    CURLM *multi{};
    curl_slist *headers{};
    std::string data;
    std::function<bool()> cancelled;
    Transport(const std::string &root, const std::string &route, std::function<bool()> stop, bool socket = false)
        : cancelled(std::move(stop)) {
        const auto url = (socket ? "ws" + root.substr(4) : root) + route;
        auto h = handle.get();
        if (!h) throw Disconnected{};
        curl_easy_setopt(h, CURLOPT_URL, url.c_str());
        curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS, 1800L);
        curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, 2500L);
        curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(h, CURLOPT_XFERINFODATA, this);
        curl_easy_setopt(
            h, CURLOPT_XFERINFOFUNCTION, +[](void *p, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
                return int(static_cast<Transport *>(p)->cancelled());
            });
        curl_easy_setopt(
            h, CURLOPT_WRITEFUNCTION, +[](char *p, size_t a, size_t b, void *ptr) -> size_t {
                auto &buf = static_cast<Transport *>(ptr)->data;
                if (a * b > frameLimit - buf.size()) return 0;
                buf.append(p, a * b);
                return a * b;
            });
        curl_easy_setopt(h, CURLOPT_WRITEDATA, this);
        if (socket) curl_easy_setopt(h, CURLOPT_CONNECT_ONLY, 2L);
        headers = curl_slist_append(nullptr, "Content-Type: application/json");
        if (const auto *token = std::getenv("BBN_RADAR_TOKEN"); token && *token) {
            auto trusted = std::getenv("BBN_RADAR_ROOT");
            if (trusted && root == trusted && root.starts_with("https://") &&
                std::string_view(token).find_first_of("\r\n") == std::string_view::npos)
                headers = curl_slist_append(headers, ("Authorization: Bearer " + std::string(token)).c_str());
        }
        curl_easy_setopt(h, CURLOPT_HTTPHEADER, headers);
    }
    ~Transport() {
        if (multi) curl_multi_remove_handle(multi, handle.get());
        curl_slist_free_all(headers);
    }
    void start(CURLM *manager) {
        if (!manager || curl_multi_add_handle(manager, handle.get()) != CURLM_OK) throw Disconnected{};
        multi = manager;
    }
    void connect() {
        if (cancelled() || curl_easy_perform(handle.get()) != CURLE_OK) throw Disconnected{};
    }
    void connectSocket() {
        // libcurl's first WebSocket handshake lazily initializes the TLS
        // backend even for ws://. Complete it once before connecting in parallel.
        static std::once_flag firstSocket;
        bool connected = false;
        std::call_once(firstSocket, [&] {
            connect();
            connected = true;
        });
        if (!connected) connect();
    }
    Json request(const char *method = "GET", const std::string &body = {}) {
        if (!body.empty()) curl_easy_setopt(handle.get(), CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(handle.get(), CURLOPT_CUSTOMREQUEST, method);
        connect();
        return response();
    }
    Json response() const {
        long status{};
        curl_easy_getinfo(handle.get(), CURLINFO_RESPONSE_CODE, &status);
        if (status < 200 || status >= 300) throw Disconnected{status};
        return Json::parse(data);
    }
    void subscribe(const std::string &id, bool useCompass) {
        Json paths = Json::array();
        for (auto path :
             {"radars." + id + ".controls.*", "radars." + id + ".targets.*", "notifications.radar." + id + ".*",
              std::string("navigation.position"),
              std::string("navigation.courseOverGroundTrue"), std::string("navigation.gnss.fixValid")})
            paths.push_back({{"path", path}});
        if (useCompass) paths.push_back({{"path", "navigation.headingTrue"}});
        subscribe(paths);
    }
    void subscribe(const Json &paths) {
        auto text = Json{{"context", "vessels.self"}, {"subscribe", paths}}.dump();
        size_t sent{};
        if (curl_ws_send(handle.get(), text.data(), text.size(), &sent, 0, CURLWS_TEXT) != CURLE_OK ||
            sent != text.size())
            throw Disconnected{};
    }
    std::optional<std::string> receive(int kind) {
        char buf[32768];
        for (int i = 0; i < 64; ++i) {
            const curl_ws_frame *meta{};
            size_t size{};
            auto result = curl_ws_recv(handle.get(), buf, sizeof(buf), &size, &meta);
            if (result == CURLE_AGAIN) break;
            if (result != CURLE_OK || !meta || (meta->flags & CURLWS_CLOSE)) throw Disconnected{};
            if (meta->flags & (CURLWS_PING | CURLWS_PONG)) continue;
            if (data.empty() && !(meta->flags & kind)) throw Disconnected{};
            if (size > frameLimit - data.size() || meta->bytesleft > curl_off_t(frameLimit - data.size() - size))
                throw Disconnected{};
            data.append(buf, size);
            if (!meta->bytesleft && !(meta->flags & CURLWS_CONT)) return std::exchange(data, {});
        }
        return {};
    }
};

// Drive both periodic reads without waiting on either server response.
// Destroying the session removes the handles before freeing the manager.
struct Refresh {
    std::unique_ptr<CURLM, decltype(&curl_multi_cleanup)> manager{curl_multi_init(), curl_multi_cleanup};
    Transport list, capabilities;
    Refresh(const std::string &root, const std::string &base, const std::string &path,
            const std::function<bool()> &stop)
        : list(root, base, stop), capabilities(root, path + "/capabilities", stop) {
        list.start(manager.get());
        capabilities.start(manager.get());
    }
    bool ready() {
        int running{}, remaining{};
        if (curl_multi_perform(manager.get(), &running) != CURLM_OK) throw Disconnected{};
        while (auto *msg = curl_multi_info_read(manager.get(), &remaining))
            if (msg->msg == CURLMSG_DONE && msg->data.result != CURLE_OK) throw Disconnected{};
        return !running;
    }
};
#endif

Returns simulate(const State &s, std::uint64_t &sequence, RadarTime now, unsigned count) {
    Returns rows;
    for (unsigned j = 0; j < count; ++j) {
        auto &obs = rows.emplace_back();
        auto &r = obs.spoke;
        r.angle = sequence % s.source.slots;
        r.bearing = (r.angle + 54) % s.source.slots;
        r.sequence = ++sequence;
        r.rangeMeters = s.range;
        r.antenna = GeoPosition{38.234333333, -74.536333333};
        r.samples.resize(s.source.maxSamples);
        const double a = *r.bearing * 2 * std::numbers::pi / s.source.slots;
        for (unsigned i = 1; i < r.samples.size(); ++i) {
            double x = i * std::sin(a), y = i * std::cos(a);
            const unsigned hash = (i * 4517u + *r.bearing * 743u) * 2654435761u;
            double shore = std::abs(x + 30 * std::sin(y * .03) + .18 * y) - 142 - 10 * std::cos(.09 * y);
            if ((shore > 0 && shore < 16 && hash % 7 > 1) || (std::abs(y - 70) < 3 && x < -83 && x > -148))
                r.samples[i] = 1 + (hash % 3);
            if (std::hypot(x - 73, y - 87) < 6) r.samples[i] = 4;
            if (std::hypot(x + 42, y + 101) < 5) r.samples[i] = 5;
            if (hash % 983 == 0) r.samples[i] = 1;
        }
        normalize(obs, s, now, 0);
    }
    return rows;
}
} // namespace

AlarmStream::AlarmStream(Selection channel)
    : worker([this, channel](std::stop_token stop) { run(stop, channel); }) {}

AlarmUpdates AlarmStream::take() {
    std::lock_guard lock(mutex);
    return {pending.status, std::exchange(pending.changes, {})};
}

void AlarmStream::run(std::stop_token stop, const Selection& sel) {
    auto status = [&](Monitoring state) {
        std::lock_guard lock(mutex);
        pending.status = state;
    };
#ifndef HELM_RADAR_NETWORK
    status(Monitoring::lost);
#else
    static const auto initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (initialized != CURLE_OK || !safeKey(sel.id) ||
        (!sel.root.starts_with("http://") && !sel.root.starts_with("https://")) ||
        sel.root.size() > 320 || sel.root.find_first_of("@?# \t\n\r") != sel.root.npos)
        return status(Monitoring::lost);
    auto cancelled = [&] { return stop.stop_requested(); };
    auto live = [&] {
        State info;
        discover(info, Transport(sel.root, "/signalk/v2/api/vessels/self/radars", cancelled).request());
        const auto& scanner = info.radars.at(sel.id);
        return !scanner.value("replay", false) && scanner.value("brand", "") != "Emulator";
    };
    auto backoff = 250ms;
    while (!cancelled()) {
        try {
            if (!live()) {
                status(Monitoring::excluded);
                backoff = 5s;
            } else {
                Transport stream(sel.root, "/signalk/v1/stream?subscribe=none&sendCachedValues=true", cancelled, true);
                stream.connectSocket();
                stream.subscribe(Json::array({{{"path", "notifications.radar." + sel.id + ".*"}}}));
                status(Monitoring::live);
                std::string self = "vessels.self";
                auto refresh = Clock::now() + 5s;
                while (!cancelled()) {
                    if (Clock::now() >= refresh) {
                        if (!live()) throw Disconnected{};
                        refresh = Clock::now() + 5s;
                        backoff = 250ms;
                    }
                    auto data = stream.receive(CURLWS_TEXT);
                    if (!data) {
                        std::this_thread::sleep_for(20ms);
                        continue;
                    }
                    const auto message = Json::parse(*data);
                    if (!message.contains("updates")) {
                        if (message.contains("self")) self = message.at("self").get<std::string>();
                        continue;
                    }
                    auto context = message.value("context", "vessels.self");
                    if (context != "vessels.self" && context != self) continue;
                    const auto wall = utcMillis();
                    for (const auto& update : message.at("updates")) {
                        if (!update.contains("values")) continue;
                        for (const auto& item : update.at("values")) {
                            auto change = notification(update, item, sel.id, wall);
                            if (!change) continue;
                            std::lock_guard lock(mutex);
                            if (pending.changes.size() >= 1024) throw Disconnected{};
                            pending.changes.push_back(std::move(*change));
                        }
                    }
                }
            }
        } catch (const Disconnected&) {
            status(Monitoring::lost);
        } catch (const std::exception&) {
            status(Monitoring::lost);
        }
        for (auto end = Clock::now() + backoff; !cancelled() && Clock::now() < end;)
            std::this_thread::sleep_for(25ms);
        backoff = std::min(8000ms, 2 * backoff);
    }
#endif
}

void Client::display(Selection sel, unsigned mask) {
    std::lock_guard lock(mutex);
    if (sel == selected && bool(mask & 3) == bool(consumers & 3) && bool(mask) == bool(consumers)) {
        consumers = mask;
        return;
    }
    selected = std::move(sel);
    consumers = mask;
    ++epoch;
    pending = {};
    queued = 0;
    intent.reset();
    if (mask) {
        pending.state.connection = "Searching";
        if (!worker.joinable()) worker = std::jthread([this](std::stop_token stop) { run(stop); });
    }
}
Update Client::take() {
    std::lock_guard lock(mutex);
    queued = 0;
    return {pending.state, std::exchange(pending.batches, {})};
}
void Client::authorize(bool yes) {
    std::lock_guard lock(mutex);
    auto &s = pending.state;
    s.authorized = yes && s.online && !s.demo && !s.source.replay;
    if (!s.authorized && intent) {
        intent.reset();
        s.command = "Cancelled";
    }
}
bool Client::send(Intent cmd) {
    std::lock_guard lock(mutex);
    if (intent || pending.state.command == "Pending" || !allowed(pending.state, cmd)) return false;
    pending.state.command = "Pending";
    intent = std::move(cmd);
    return true;
}

void Client::run(std::stop_token stop) {
    auto backoff = 250ms;
    while (!stop.stop_requested()) {
        Selection sel;
        unsigned mask;
        std::uint64_t current;
        {
            std::lock_guard lock(mutex);
            current = epoch;
            sel = selected;
            mask = consumers;
        }
        if (!mask) {
            std::this_thread::sleep_for(50ms);
            continue;
        }
        auto start = Clock::now();
        std::string reason = "Disconnected";
        try {
            session(stop, sel, current, mask & 3);
        } catch (const std::domain_error &) {
            reason = "Incompatible API";
        } catch (const std::exception &) {
            reason = "Invalid radar data";
        } catch (const Disconnected &) {
        }
        bool retry;
        {
            std::lock_guard lock(mutex);
            retry = epoch == current;
            if (retry) {
                auto previous = std::move(pending.state);
                pending = {};
                pending.state.connection = reason;
                pending.state.radars = std::move(previous.radars);
                pending.state.rejected = previous.rejected + 1;
                pending.state.command = previous.command == "Pending" ? "Unconfirmed" : previous.command;
                intent.reset();
                queued = 0;
            }
        }
        if (!retry || Clock::now() - start > 10s) backoff = 250ms;
        if (!retry) continue;
        for (auto end = Clock::now() + backoff; !stop.stop_requested() && Clock::now() < end;) {
            std::this_thread::sleep_for(25ms);
            std::lock_guard lock(mutex);
            if (epoch != current) break;
        }
        backoff = std::min(8000ms, backoff * 2);
    }
}

void Client::session(std::stop_token stop, Selection sel, std::uint64_t current, bool visible) {
    State s;
    std::uint64_t sequence{};
    auto cancelled = [&] {
        std::lock_guard lock(mutex);
        return stop.stop_requested() || epoch != current;
    };
    auto publish = [&](Returns rows = {}, bool metadata = true) {
        std::lock_guard lock(mutex);
        if (epoch != current) return;
        auto &out = pending.state;
        if (metadata) {
            s.authorized = out.authorized;
            // The mailbox owns the command status. Only an explicit result
            // from the worker may replace it during a metadata refresh.
            auto command = s.command.empty() ? std::move(out.command) : std::exchange(s.command, {});
            out = s;
            out.command = std::move(command);
        }
        out.dropped = s.dropped;
        out.bytes = s.bytes;
        out.rejected = s.rejected;
        if (rows.empty()) return;
        const auto range = rows.front().spoke.rangeMeters;
        if (range != s.range) {
            pending.batches.clear();
            queued = 0;
            s.range = out.range = range;
            s.source.generation = out.source.generation = ++generation;
        }
        while (!pending.batches.empty() && queued + rows.size() > s.source.slots + 512) {
            queued -= pending.batches.front().size();
            s.dropped += pending.batches.front().size();
            pending.batches.pop_front();
        }
        out.dropped = s.dropped;
        queued += rows.size();
        pending.batches.push_back(std::move(rows));
    };
#ifdef HELM_AVAHI
    if (sel.root == "mdns") {
        s.connection = "Finding Mayara servers";
        publish();
        s.roots = network::discover("_mayara-http._tcp", cancelled);
        for (auto &root : s.roots) root.insert(0, "http://");
        s.connection = s.roots.empty() ? "No servers found" : "Select server";
        publish();
        while (!cancelled()) std::this_thread::sleep_for(50ms);
        return;
    }
#endif
    if (sel.root.empty()) {
        s.demo = s.online = true;
        s.connection = "Simulation";
        s.range = 2778;
        s.source = {"simulation",
                    ++generation,
                    512,
                    256,
                    false,
                    false,
                    {{},
                     {EchoKind::intensity, 16, 155, 82, 220},
                     {EchoKind::intensity, 86, 251, 41, 255},
                     {EchoKind::intensity, 255, 234, 46, 255},
                     {EchoKind::approaching, 255, 73, 62, 255},
                     {EchoKind::receding, 51, 206, 255, 255}}};
        s.values = {{"power", {{"value", 2}}}, {"range", {{"value", 2778}}}, {"gain", {{"value", 72}}},
                    {"sea", {{"value", 25}}},  {"rain", {{"value", 10}}},    {"doppler", {{"value", 1}}}};
        if (!visible && sel.id.empty()) {
            s.online = false;
            s.source = {};
            s.connection = "Enter the Signal K service root";
            publish();
            while (!cancelled()) std::this_thread::sleep_for(50ms);
            return;
        }
        publish(simulate(s, sequence, Clock::now(), 512));
        while (!cancelled()) {
            std::this_thread::sleep_for(50ms);
            publish(simulate(s, sequence, Clock::now(), 10), false);
        }
        return;
    }
#ifdef HELM_RADAR_NETWORK
    static const auto initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (initialized != CURLE_OK) throw Disconnected{};
    if ((!sel.root.starts_with("http://") && !sel.root.starts_with("https://")) || sel.root.size() > 320 ||
        sel.root.find_first_of("@?# \t\n\r") != sel.root.npos || (!sel.id.empty() && !safeKey(sel.id)))
        throw std::invalid_argument("Invalid server");
    const std::string base = "/signalk/v2/api/vessels/self/radars", path = base + "/" + sel.id;
    auto get = [&](const std::string &route) { return Transport(sel.root, route, cancelled).request(); };
    while (!cancelled()) {
        discover(s, get(base));
        if (!sel.id.empty() && s.radars.contains(sel.id)) break;
        s.connection = s.radars.empty() ? "Searching" : "Select channel";
        publish();
        for (int n = 0; n < 100 && !cancelled(); ++n) std::this_thread::sleep_for(25ms);
    }
    if (cancelled()) return;
    auto caps = get(path + "/capabilities");
    capabilities(s, caps, sel);
    s.source.generation = ++generation;
    Transport stream(sel.root, "/signalk/v1/stream?subscribe=none&sendCachedValues=true", cancelled, true);
    stream.connectSocket();
    stream.subscribe(sel.id, useCompass);
    // Start listening before taking snapshots. Buffered deltas are applied
    // afterwards so the REST reads cannot overwrite a newer stream value.
    auto snapshot = [&] {
        auto controls = get(path + "/controls");
        auto targets = Json::array();
        try {
            targets = get(path + "/targets");
            s.targetsSupported = true;
        } catch (const Disconnected &e) {
            // ARPA is optional. GET targets returns 501 if unsupported
            // (Radar API 3.4), or 400 if disabled (Mayara --targets none).
            // This exception applies only to the read-only targets snapshot.
            if (e.status != 501 && e.status != 400) throw;
            s.targetsSupported = false;
        }
        if (!controls.is_object() || controls.size() > 256 || !targets.is_array() || targets.size() > 512)
            throw Disconnected{};
        Json changes = Json::array();
        for (auto &[key, v] : controls.items())
            changes.push_back({{"path", "radars." + sel.id + ".controls." + key}, {"value", v}});
        for (auto &t : targets)
            changes.push_back(
                {{"path", "radars." + sel.id + ".targets." + std::to_string(t.at("id").get<unsigned>())},
                 {"value", t}});
        s.values = Json::object();
        s.targets = Json::object();
        s.targetTimes.clear();
        delta(s, Json{{"updates", Json::array({{{"values", changes}}})}}, sel.id);
    };
    snapshot();
    Transport spokes(sel.root, path + "/spokes", cancelled, true);
    if (visible) spokes.connectSocket();
    s.online = true;
    s.connection = "Connected";
    auto refresh = Clock::now() + 5s, confirm = Clock::time_point::max();
    std::optional<Refresh> polling;
    std::string self = "vessels.self";
    std::optional<Intent> waiting;
    std::int64_t latest{};
    bool changed = true;
    while (!cancelled()) {
        for (int n = 0; n < 64; ++n) {
            auto data = stream.receive(CURLWS_TEXT);
            if (!data) break;
            auto message = Json::parse(*data);
            if (message.contains("self") && !message.contains("updates"))
                self = message.at("self").get<std::string>();
            auto ctx = message.value("context", "vessels.self");
            if (ctx != self && ctx != "vessels.self") continue;
            delta(s, message, sel.id, utcMillis(), useCompass);
            changed = true;
        }
        if (waiting) {
            const auto &key = waiting->key;
            auto matches = [&] {
                if (waiting->action != Intent::control && !s.targetsSupported) return false;
                if (waiting->action == Intent::cancel) return !s.targets.contains(key);
                if (waiting->action == Intent::acquire) return s.targets.contains(key);
                if (!s.values.contains(key)) return false;
                auto &value = s.values.at(key);
                for (auto &[k, v] : waiting->body.items())
                    if (!value.contains(k) || value.at(k) != v) return false;
                return true;
            };
            if (!matches() && Clock::now() >= confirm) snapshot();
            if (matches() || Clock::now() >= confirm) {
                s.command = matches() ? "Confirmed" : "Unconfirmed";
                waiting.reset();
                changed = true;
            }
        }
        if (changed) {
            publish();
            changed = false;
        }
        std::optional<Intent> cmd;
        {
            std::lock_guard lock(mutex);
            if (epoch != current) return;
            s.authorized = pending.state.authorized;
            cmd = std::exchange(intent, {});
        }
        if (cmd) {
            s.command = "Refused";
            if (allowed(s, *cmd)) {
                bool control = cmd->action == Intent::control, cancel = cmd->action == Intent::cancel;
                auto route = path + (control  ? "/controls/" + cmd->key
                                     : cancel ? "/targets/" + cmd->key
                                              : "/targets");
                try {
                    auto response = Transport(sel.root, route, cancelled)
                                        .request(control  ? "PUT"
                                                 : cancel ? "DELETE"
                                                          : "POST",
                                                 cancel ? "" : cmd->body.dump());
                    auto code = response.value("statusCode", 0);
                    if (response.value("state", "") == "COMPLETED" && code >= 200 && code < 300) {
                        if (cmd->action == Intent::acquire)
                            cmd->key = std::to_string(response.at("targetId").get<unsigned>());
                        waiting = std::move(cmd);
                        s.command = "Pending";
                        confirm = Clock::now() + 2s;
                    }
                } catch (const Disconnected &e) {
                    // A client error is a refusal. A timeout, broken connection
                    // or server fault may follow a completed operation. Read
                    // back state in that case, without repeating the write.
                    if (e.status >= 400 && e.status < 500 && e.status != 408) {
                        s.command = "Refused";
                    } else {
                        s.command = "Unconfirmed";
                        snapshot();
                    }
                }
            }
            publish();
        }
        if (!polling && Clock::now() >= refresh) polling.emplace(sel.root, base, path, cancelled);
        if (polling && polling->ready()) {
            discover(s, polling->list.response());
            if (!s.radars.contains(sel.id) || s.radars.at(sel.id).value("replay", false) != s.source.replay ||
                polling->capabilities.response() != caps)
                throw Disconnected{};
            polling.reset();
            publish();
            refresh = Clock::now() + 5s;
        }
        if (!visible) {
            std::this_thread::sleep_for(20ms);
            continue;
        }
        auto message = spokes.receive(CURLWS_BINARY);
        if (!message) {
            std::this_thread::sleep_for(pauseTime);
            continue;
        }
        s.bytes += message->size();
        try {
            auto wall = utcMillis();
            auto rows = decode({reinterpret_cast<const std::uint8_t *>(message->data()), message->size()}, s,
                               Clock::now(), wall, sequence);
            Returns part;
            bool rewound = false;
            for (auto &obs : rows) {
                auto stamp = obs.spoke.unixMillis.value_or(0);
                // A timestamp too far in the future has no usable clock
                // alignment. Keep relative data without poisoning the ordering
                // watermark for all later, correctly timestamped spokes.
                if (!s.source.replay && stamp > wall + clockTolerance.count()) stamp = 0;
                if (stamp && stamp < latest) {
                    if (!s.rewindReplay(latest, stamp)) {
                        ++s.dropped;
                        continue;
                    }
                    rewound = true;
                    part.clear();
                }
                if (stamp) latest = stamp;
                if (!part.empty() && part.back().spoke.rangeMeters != obs.spoke.rangeMeters) part.clear();
                part.push_back(std::move(obs));
            }
            // Publish cleared target metadata atomically with the first
            // post-seek spokes, even if no target delta follows the seek.
            publish(std::move(part), rewound);
        } catch (const std::invalid_argument &) {
            ++s.rejected;
            ++sequence;
            publish();
        }
    }
#else
    (void)visible;
    s.connection = "Network unavailable";
    publish();
    while (!cancelled()) std::this_thread::sleep_for(50ms);
#endif
}
} // namespace helm::radar
