#include "control.hpp"
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <sstream>

namespace helm::pilot {
using namespace std::chrono_literals;
using Json = nlohmann::json;
namespace {
bool identifier(const std::string& id) {
    return !id.empty() && id.size() <= 80 && id.front() != '_' &&
           id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == id.npos;
}
size_t append(char* ptr, size_t size, size_t count, void* data) {
    auto& body = *static_cast<std::string*>(data);
    if (body.size() + size * count > 65536) return 0;
    body.append(ptr, size * count);
    return size * count;
}
Json call(const std::string& url, Action action) {
    static const auto initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (initialized != CURLE_OK) throw std::runtime_error("Unavailable");
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), curl_easy_cleanup);
    auto c = handle.get();
    if (!c) throw std::runtime_error("Unavailable");
    std::string body;
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(
        curl_slist_append(nullptr, "Content-Type: application/json"), curl_slist_free_all);
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers.get());
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, 1200L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, append);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &body);
    if (action == Action::starboard || action == Action::port) {
        curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, "PUT");
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, action == Action::starboard ?
                         R"({"value":1,"units":"deg"})" : R"({"value":-1,"units":"deg"})");
    } else if (action != Action::read) curl_easy_setopt(c, CURLOPT_POSTFIELDS, "{}");
    if (curl_easy_perform(c) != CURLE_OK) throw std::runtime_error("No reply");
    long code{};
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    if (code != 200) throw std::runtime_error("Request rejected");
    auto data = Json::parse(body);
    if (action != Action::read && data.value("statusCode", 0) != 200)
        throw std::runtime_error("Unconfirmed command");
    return data;
}
std::string setting(const char* key) {
    auto value = std::getenv(key);
    return value ? value : "";
}
}

bool Status::fresh(Clock::time_point now) const {
    return now >= received && now - received < 2s;
}
bool Status::allows(Action action, bool heading, Clock::time_point now) const {
    if (!fresh(now)) return false;
    if (action == Action::standby) return engaged;
    if (!supported || !heading || mode != "compass" || !degrees || !std::isfinite(*degrees) || *degrees < 0 || *degrees > 360) return false;
    if (action == Action::engage) return !engaged;
    return engaged && (action == Action::port || action == Action::starboard);
}

static Response exchange(const std::string& root, const std::string& id, Action action) try {
    if (!identifier(id) || (!root.starts_with("https://") && !root.starts_with("http://127.0.0.1:")) ||
        root.find_first_of("@?# \t\r\n") != root.npos) return {{}, "Invalid pilot configuration"};
    const auto path = root + "/signalk/v2/api/vessels/self/autopilots/" + id;
    if (action != Action::read) {
        auto suffix = action == Action::engage ? "/engage" : action == Action::standby ? "/disengage" : "/target/adjust";
        call(path + suffix, action);
    }
    const auto requested = Clock::now();
    auto data = call(path, Action::read);
    Status status;
    status.state = data.at("state").get<std::string>();
    if (status.state.empty() || status.state == "off-line") return {{}, "Pilot offline"};
    status.engaged = data.at("engaged").get<bool>();
    if (data.at("mode").is_string()) status.mode = data["mode"];
    if (data.at("target").is_number()) status.degrees = data.at("target").get<double>() * 180 / std::numbers::pi;
    auto& options = data.at("options");
    bool current = false, canEngage = false, canStop = false;
    for (auto& s : options.at("states")) {
        bool engaged = s.at("engaged").get<bool>();
        current |= s.at("name") == status.state && engaged == status.engaged;
        canEngage |= engaged;
        canStop |= !engaged;
    }
    for (auto& mode : options.at("modes"))
        if (mode == "compass") status.supported = current && canEngage && canStop;
    status.received = requested;
    return {status, {}};
} catch (const std::exception&) {
    return {{}, action == Action::read ? "Pilot unavailable" : "Command unconfirmed · check pilot"};
}

Controller::Controller() : Controller(setting("BBN_PILOT_SERVER"), setting("BBN_PILOT_IDS")) {}
Controller::Controller(std::string root, std::string devices) : server(std::move(root)) {
    if (server.empty()) return;
    std::istringstream input(devices);
    for (std::string entry; ids.size() < 16 && std::getline(input, entry, ',');) {
        const auto colon = entry.find(':');
        auto id = entry.substr(0, colon);
        auto protocol = colon == entry.npos ? "Signal K" : entry.substr(colon + 1);
        if (protocol != "Signal K" && protocol != "SeaTalk1" && protocol != "NMEA0183" &&
            protocol != "NMEA2000" && protocol != "Pypilot") continue;
        if (identifier(id) && std::ranges::find(ids, id, &Device::id) == ids.end())
            ids.push_back({id, protocol});
    }
}
bool Controller::canGuide() const {
    return protocol() == "Pypilot" && !confirming && !locked && state &&
           state->fresh(Clock::now()) && !state->engaged && !pending();
}
bool Controller::advanceGuide() {
    if (!canGuide()) return false;
    step = step == steps ? 0 : step + 1;
    return true;
}
bool Controller::selectNext() {
    if (!selectable()) return false;
    index = index % ids.size() + 1;
    confirming = false;
    state.reset();
    message.clear();
    start(Action::read);
    return true;
}
void Controller::start(Action cmd) {
    action = cmd;
    try {
        operation = std::async(std::launch::async, &pilot::exchange, server, selected(), cmd);
    } catch (const std::system_error&) {
        state.reset();
        confirming = false;
        cancelGuide();
        next = Clock::now() + 1s;
        message = "Pilot unavailable";
    }
}
bool Controller::beginEngage(bool heading) {
    auto now = Clock::now();
    if (guiding() || pending() || !state || !state->allows(Action::engage, heading, now)) return false;
    confirming = true;
    confirmUntil = now + 8s;
    return true;
}
bool Controller::request(Action cmd, bool heading) {
    auto now = Clock::now();
    bool authorized = cmd != Action::engage || (confirming && now < confirmUntil);
    confirming = false;
    if (guiding() || !authorized || pending() || !state || !state->allows(cmd, heading, now)) return false;
    message = "Awaiting device";
    locked = true;
    start(cmd);
    return true;
}
bool Controller::update() {
    if (!index) return false;
    auto now = Clock::now();
    if (confirming && now >= confirmUntil) {
        confirming = false;
        return true;
    }
    if (pending() && operation.wait_for(0s) == std::future_status::ready) {
        auto response = operation.get();
        auto previous = state;
        state = response.state;
        if (!state || !previous || previous->engaged != state->engaged || previous->mode != state->mode ||
            previous->state != state->state || previous->degrees != state->degrees || !previous->fresh(now) ||
            !state->fresh(now) || !state->supported) confirming = false;
        if (state && !state->fresh(now)) {
            state.reset();
            response.message = "Pilot data stale";
        }
        if (state) locked = state->engaged;
        if (!state || state->engaged || !previous || !previous->fresh(now)) cancelGuide();
        if (action != Action::read || !response.message.empty() || message == "Pilot unavailable" ||
            message == "Pilot data stale" || message == "Pilot offline")
            message = response.message;
        if (state && ((action == Action::engage && !state->engaged) ||
                      (action == Action::standby && state->engaged))) message = "Change unconfirmed";
        if (state && previous && (action == Action::port || action == Action::starboard)) {
            const double expected = *previous->degrees + (action == Action::port ? -1. : 1.);
            if (!state->engaged || !state->degrees || std::abs(std::remainder(*state->degrees - expected, 360.)) > .1)
                message = "Target unconfirmed";
        }
        next = now + 750ms;
        // Even an unchanged status finishes a request that disabled the controls.
        return true;
    }
    if (!pending() && now >= next) {
        start(Action::read);
        return true;
    }
    if (state && !state->fresh(now)) {
        confirming = false;
        cancelGuide();
        state.reset();
        message = "Pilot data stale";
        return true;
    }
    return false;
}
}
