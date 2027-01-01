/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "vessel_data/api/preferences.hpp"
#include "vessel_data/api/serial.hpp"
#include <fstream>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

namespace helm::vessel {
using Json = nlohmann::json;
namespace fs = std::filesystem;
namespace {
bool text(const std::string& value, size_t limit) {
    return value.size() <= limit &&
           std::ranges::none_of(value, [](unsigned char c) { return c < 32 || c == 127; });
}

int integer(const Json& object, const char* key, int low, int high) {
    const auto& n = object.at(key);
    if (!n.is_number_integer() || n < low || n > high) throw std::invalid_argument(key);
    return n.get<int>();
}
} // namespace

bool Preferences::host(std::string_view value, bool udp) {
    if (value.empty() || value.size() > 256) return false;
    unsigned char bytes[16];
    if (udp || value.find_first_not_of("0123456789.") == std::string_view::npos)
        return inet_pton(AF_INET, std::string(value).c_str(), bytes) == 1;
    if (value.starts_with('[') && value.ends_with(']'))
        return inet_pton(AF_INET6, std::string(value.substr(1, value.size() - 2)).c_str(), bytes) == 1;
    return value.front() != '.' && value.back() != '.' && value.find("..") == std::string_view::npos &&
           value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_") ==
               std::string_view::npos;
}

bool Preferences::server(std::string_view address) {
    if (address.ends_with(']')) return host(address);
    auto colon = address.rfind(':');
    if (colon == std::string_view::npos) return host(address);
    int port{};
    auto end = address.data() + address.size();
    auto result = std::from_chars(address.data() + colon + 1, end, port);
    return result.ec == std::errc{} && result.ptr == end && port > 0 && port <= 65535 &&
           host(address.substr(0, colon));
}

bool Preferences::serialPort(const std::string& path) {
#ifdef _WIN32
    return path.starts_with("COM") && path.size() > 3 &&
           path.find_first_not_of("0123456789", 3) == std::string::npos;
#else
    return path.starts_with("/dev/") && path.size() > 5 && path.find("..") == std::string::npos;
#endif
}

bool Preferences::baud(int rate) {
    return rate == autoBaud || std::ranges::find(baudRates, rate) != baudRates.end();
}

std::string Preferences::receiverName(size_t index) const {
    auto base = [&](size_t i) -> std::string {
        if (!i) return gpsName.empty() ? "GPS service" : gpsName;
        if (i == 1) return remoteName.empty() ? "Signal K" : remoteName;
        auto& entry = inputs.at(i - 2);
        if (!entry.name.empty()) return entry.name;
        constexpr const char* labels[]{"NMEA 0183", "SeaTalk 1", "UBX GPS", "AIS receiver"};
        auto& c = entry.input;
        return std::string(labels[int(c.protocol)]) + " · " + c.address +
               (c.transport == Transport::serial ? "" : ":" + std::to_string(c.portOrBaud));
    };
    auto label = base(index);
    unsigned copies = 0, ordinal = 0;
    for (size_t i = 0; i < inputs.size() + 2; ++i) {
        if (base(i) == label) {
            ++copies;
            if (i <= index) ++ordinal;
        }
    }
    return copies > 1 ? label + " (" + std::to_string(ordinal) + ")" : label;
}

bool Antenna::valid() const {
    if (forward.has_value() != starboard.has_value()) return false;
    for (auto distance : {forward, starboard, elevation})
        if (distance && (!std::isfinite(*distance) || std::abs(*distance) > 1e6)) return false;
    return true;
}

GnssReceiver gpsdReceiver(const std::string& endpoint, const std::string& device) {
    // GPSD peer slots are reused after WATCH reconnects. A device path
    // belongs to its daemon. Do not persist credentials from network URIs.
    if (endpoint.empty() || endpoint == "off" || endpoint.find_first_of("@?#") != std::string::npos ||
        device.find_first_of("@?#") != std::string::npos)
        return {};
    auto address = endpoint.find(':') == std::string::npos ? endpoint + ":2947" : endpoint;
    return {gpsSource, device.empty() ? address : address + " · " + device};
}

GnssReceiver positionReceiver(const Snapshot& s) {
    const auto& fix = s.data[Q::Position];
    if (s.mode != Mode::live || !fix.valid) return {};
    if (fix.source == gpsSource) return gpsdReceiver(s.endpoint, s.device);
    if (matchesSource(200, fix.source))
        return s.positionFeed.empty() ? GnssReceiver{} : GnssReceiver{200, s.positionFeed};
    return {fix.source, fix.peer ? std::to_string(fix.peer) : ""};
}

Antenna Preferences::antenna(const GnssReceiver& receiver) const {
    auto found = antennas.find(receiver);
    return found == antennas.end() ? Antenna{} : found->second;
}

void Preferences::forgetAntennas(unsigned connection) {
    std::erase_if(antennas, [connection](const auto& pair) { return pair.first.connection == connection; });
}

bool Preferences::valid() const {
    if (!text(gpsName, 128) || !text(remoteName, 128) || !text(disabledEndpoint, 256)) return false;
    if (gpsPriority < 0 || gpsPriority > 1000 || remotePriority < 0 || remotePriority > 1000) return false;
    if (inputs.size() > 16 || recoveryMs < 0 || recoveryMs > 60000 || !text(gpsd, 256) ||
        gpsd.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.:-_[]") !=
            std::string::npos ||
        !text(device, 127) || device.find_first_of("\"\\") != std::string::npos || !text(remote, 512) ||
        (remoteEnabled && remote.empty()) || remote.find_first_of("@?#\\ ") != std::string::npos ||
        (!remote.empty() && !remote.starts_with("http://") && !remote.starts_with("https://")))
        return false;
    std::array<bool, 256> used{};
    for (const auto& entry : inputs) {
        const auto& c = entry.input;
        if (!text(entry.name, 128) || c.id < 11 || c.id >= 200 || used[c.id] || c.address.empty() ||
            !text(c.address, c.transport == Transport::serial ? 320 : 256) || c.depthOffsetCm < -1000 ||
            c.depthOffsetCm > 1000 || c.priority < 0 || c.priority > 1000 || int(c.protocol) < 0 ||
            int(c.protocol) > 3 || int(c.transport) < 0 || int(c.transport) > 2)
            return false;
        used[c.id] = true;
        if (c.transport == Transport::serial) {
            if (!baud(c.portOrBaud) || !serialPort(c.address)) return false;
        } else if (c.portOrBaud < 1 || c.portOrBaud > 65535 ||
                   c.address.find_first_not_of(
                       "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.:-_[]") !=
                       std::string::npos)
            return false;
    }
    for (const auto& [receiver, offsets] : antennas) {
        const auto& [id, identity] = receiver;
        if (!offsets.valid() || offsets == Antenna{} || !text(identity, 512)) return false;
        if (id == gpsSource || id == 200) {
            if (identity.empty() || (id == 200 && remote.empty())) return false;
            continue;
        }
        auto it = std::ranges::find_if(inputs, [id](const Entry& e) { return e.input.id == id; });
        if (it == inputs.end() || !supports(2 + (it - inputs.begin()), Device::gnss)) return false;
        if (it->input.transport == Transport::udp) {
            uint64_t peer{};
            auto end = identity.data() + identity.size();
            auto result = std::from_chars(identity.data(), end, peer);
            if (result.ec != std::errc{} || result.ptr != end || !peer) return false;
        } else if (!identity.empty()) return false;
    }
    for (size_t k = 0; k < preferred.ids.size(); ++k) {
        auto id = preferred.ids[k];
        if (!id) continue;
        bool known = id == gpsSource ? k == size_t(Device::gnss) : id == 200 && !remote.empty();
        for (size_t i = 0; i < inputs.size(); ++i)
            if (inputs[i].input.id == id) known = supports(i + 2, Device(k));
        if (!known) return false;
    }
    return true;
}

bool Preferences::supports(size_t index, Device d) const {
    if (!selectable(d) && d != Device::ais) return false;
    if (!index) return d == Device::gnss;
    if (index == 1) return !remote.empty();
    switch (inputs.at(index - 2).input.protocol) {
    case Protocol::ais: return d == Device::ais;
    case Protocol::ubx: return d == Device::gnss;
    case Protocol::seatalk: return d != Device::ais && d != Device::gnss;
    case Protocol::nmea0183: return true;
    }
    return false;
}

bool Preferences::prefer(unsigned id, Device device, const Snapshot& view) {
    if (!selectable(device) || view.mode != Mode::live) return false;
    if (id) {
        bool eligible = false;
        for (size_t i = 0; i < signalk_mini::quantity_count; ++i)
            if (qualifies(device, Q(i)) && view.eligible(id, Q(i))) eligible = true;
        if (!eligible || id > 200) return false;
        bool enabled = id == gpsSource || (id == 200 && remoteEnabled);
        for (const auto& entry : inputs)
            if (entry.input.id == id) enabled = entry.enabled;
        if (!enabled) return false;
    }
    auto before = preferred;
    preferred.ids[size_t(device)] = static_cast<signalk_mini::SourceId>(id);
    if (valid()) return true;
    preferred = before;
    return false;
}

bool Preferences::calibrate(signalk_mini::ReceiverId sensor, int cm, const Snapshot& view) {
    const auto& raw = view.data[Q::DepthTransducerM];
    if (view.mode != Mode::live || !raw.valid || raw.receiver() != sensor || cm < -1000 || cm > 1000)
        return false;
    for (auto& entry : inputs) {
        auto& c = entry.input;
        if (c.id != sensor.source || !entry.enabled) continue;
        // An explicit reset removes the saved calibration. Never transfer a
        // nonzero correction to a replacement sender on the same listener.
        if (cm && c.depthPeer && *c.depthPeer != sensor.peer && c.depthOffsetCm) return false;
        c.depthOffsetCm = cm;
        c.depthPeer = cm ? std::optional<uint64_t>{sensor.peer} : std::nullopt;
        return true;
    }
    return false;
}

Options Preferences::options(std::string endpoint, std::string pin) const {
    Options result;
    result.endpoint = endpoint.empty() ? gpsd : std::move(endpoint);
    result.device = pin.empty() ? device : std::move(pin);
    result.preferred = preferred;
    result.gpsPriority = gpsPriority;
    result.remotePriority = remotePriority;
    result.recovery = std::chrono::milliseconds(recoveryMs);
    for (const auto& e : inputs) {
        if (!e.enabled) continue;
        result.inputs.push_back(e.input);
    }
    if (remoteEnabled) result.signalk = remote;
    return result;
}

std::optional<Preferences> Preferences::load(const fs::path& path) try {
    if (!fs::exists(path)) return Preferences{};
    if (fs::file_size(path) > 32768) return {};
    std::ifstream in(path);
    auto j = Json::parse(in);
    if (integer(j, "version", 2, 2) != 2 || !j.at("inputs").is_array() || j.at("inputs").size() > 16)
        return {};
    Preferences p;
    const auto& sources = j.at("preferredSources");
    if (!sources.is_object() || sources.size() != deviceKeys.size()) return {};
    for (size_t i = 0; i < deviceKeys.size(); ++i)
        p.preferred.ids[i] = integer(sources, deviceKeys[i], 0, 200);
    j.at("gpsd").get_to(p.gpsd);
    p.gpsName = j.value("gpsName", "");
    p.remoteName = j.value("remoteName", "");
    p.disabledEndpoint = j.value("disabledEndpoint", "");
    j.at("device").get_to(p.device);
    j.at("remote").get_to(p.remote);
    p.remoteEnabled = j.value("remoteEnabled", false);
    if (j.contains("gpsPriority")) p.gpsPriority = integer(j, "gpsPriority", 0, 1000);
    if (j.contains("remotePriority")) p.remotePriority = integer(j, "remotePriority", 0, 1000);
    p.recoveryMs = integer(j, "recoveryMs", 0, 60000);
    for (const auto& v : j.at("inputs")) {
        Input c{static_cast<uint8_t>(integer(v, "id", 11, 199)),
                static_cast<Protocol>(integer(v, "protocol", 0, 3)),
                static_cast<Transport>(integer(v, "transport", 0, 2)),
                v.at("address").get<std::string>(),
                integer(v, "portOrBaud", 0, 921600),
                integer(v, "priority", 0, 1000),
                v.at("independentMotion").get<bool>()};
        if (v.contains("depthOffsetCm")) c.depthOffsetCm = integer(v, "depthOffsetCm", -1000, 1000);
        if (v.contains("depthPeer")) {
            if (!v.at("depthPeer").is_number_unsigned()) return {};
            c.depthPeer = v.at("depthPeer").get<uint64_t>();
        }
        p.inputs.push_back({std::move(c), v.at("enabled").get<bool>(), v.value("name", "")});
    }
    if (j.contains("antennas")) {
        if (!j.at("antennas").is_array()) return {};
        for (const auto& a : j.at("antennas")) {
            GnssReceiver receiver{unsigned(integer(a, "connection", gpsSource, 200)),
                                  a.at("receiver").get<std::string>()};
            auto distance = [&](const char* key) -> std::optional<double> {
                if (!a.contains(key)) return {};
                if (!a.at(key).is_number()) throw std::invalid_argument(key);
                return a.at(key).get<double>();
            };
            Antenna offsets{distance("forwardMeters"), distance("starboardMeters"), distance("elevationMeters")};
            if (!p.antennas.emplace(receiver, offsets).second) return {};
        }
    }
    if (!p.valid()) return {};
    return p;
} catch (const std::exception&) {
    return {};
}

bool Preferences::save(const fs::path& path) const try {
    if (!valid() || path.empty()) return false;
    Json items = Json::array();
    for (const auto& e : inputs) {
        auto& c = e.input;
        items.push_back({{"id", c.id},
                         {"protocol", int(c.protocol)},
                         {"transport", int(c.transport)},
                         {"address", c.address},
                         {"portOrBaud", c.portOrBaud},
                         {"priority", c.priority},
                         {"depthOffsetCm", c.depthOffsetCm},
                         {"independentMotion", c.independentMotion},
                         {"name", e.name},
                         {"enabled", e.enabled}});
        if (c.depthPeer) items.back()["depthPeer"] = *c.depthPeer;
    }
    Json j = {
        {"version", 2},   {"gpsd", gpsd}, {"device", device}, {"remote", remote}, {"recoveryMs", recoveryMs},
        {"inputs", items}};
    for (size_t i = 0; i < deviceKeys.size(); ++i)
        j["preferredSources"][deviceKeys[i]] = preferred.ids[i];
    for (const auto& [receiver, offsets] : antennas) {
        Json a{{"connection", receiver.connection}, {"receiver", receiver.identity}};
        if (offsets.forward) a["forwardMeters"] = *offsets.forward;
        if (offsets.starboard) a["starboardMeters"] = *offsets.starboard;
        if (offsets.elevation) a["elevationMeters"] = *offsets.elevation;
        j["antennas"].push_back(std::move(a));
    }
    j["gpsName"] = gpsName;
    j["remoteName"] = remoteName;
    j["disabledEndpoint"] = disabledEndpoint;
    j["remoteEnabled"] = remoteEnabled;
    j["gpsPriority"] = gpsPriority;
    j["remotePriority"] = remotePriority;
    auto tmp = path;
    tmp += ".tmp";
    std::ofstream out(tmp);
    auto content = j.dump(2);
    if (content.size() > 32768) return false;
    out << content;
    out.close();
    if (!out) return false;
    fs::rename(tmp, path);
    return true;
} catch (const std::exception&) {
    return false;
}
} // namespace helm::vessel
