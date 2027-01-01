#include "vessel_data/api/preferences.hpp"
#include <fstream>
#include <nlohmann/json.hpp>
#include <algorithm>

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

bool Preferences::valid() const {
    if (gpsPriority < 0 || gpsPriority > 1000 || remotePriority < 0 || remotePriority > 1000) return false;
    if (inputs.size() > 16 || recoveryMs < 0 || recoveryMs > 60000 || !text(gpsd, 256) ||
        gpsd.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.:-_[]") !=
            std::string::npos ||
        !text(device, 127) || device.find_first_of("\"\\") != std::string::npos || !text(remote, 512) ||
        (remoteEnabled && remote.empty()) || remote.find_first_of("@?#\\ ") != std::string::npos ||
        (!remote.empty() && !remote.starts_with("http://") && !remote.starts_with("https://")))
        return false;
    std::array<bool, 256> used{};
    constexpr int rates[]{1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600};
    for (const auto& entry : inputs) {
        const auto& c = entry.input;
        if (c.id < 11 || c.id >= 200 || used[c.id] || c.address.empty() || !text(c.address, 256) ||
            c.depthOffsetCm < -1000 || c.depthOffsetCm > 1000 || c.priority < 0 || c.priority > 1000 ||
            int(c.protocol) < 0 || int(c.protocol) > 3 || int(c.transport) < 0 || int(c.transport) > 2)
            return false;
        used[c.id] = true;
        if (c.transport == Transport::serial) {
            if (std::ranges::find(rates, c.portOrBaud) == std::end(rates)) return false;
#ifdef _WIN32
            if (!c.address.starts_with("COM") || c.address.size() < 4 ||
                c.address.find_first_not_of("0123456789", 3) != std::string::npos)
                return false;
#else
            if (!c.address.starts_with("/dev/") || c.address.find("..") != std::string::npos) return false;
#endif
        } else if (c.portOrBaud < 1 || c.portOrBaud > 65535 ||
                   c.address.find_first_not_of(
                       "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.:-_[]") !=
                       std::string::npos)
            return false;
    }
    return true;
}

Options Preferences::options(std::string endpoint, std::string pin) const {
    Options result;
    result.endpoint = endpoint.empty() ? gpsd : std::move(endpoint);
    result.device = pin.empty() ? device : std::move(pin);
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
    if (integer(j, "version", 1, 1) != 1 || !j.at("inputs").is_array() || j.at("inputs").size() > 16)
        return {};
    Preferences p;
    j.at("gpsd").get_to(p.gpsd);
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
                integer(v, "portOrBaud", 1, 921600),
                integer(v, "priority", 0, 1000),
                v.at("independentMotion").get<bool>()};
        if (v.contains("depthOffsetCm")) c.depthOffsetCm = integer(v, "depthOffsetCm", -1000, 1000);
        p.inputs.push_back({std::move(c), v.at("enabled").get<bool>()});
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
                         {"enabled", e.enabled}});
    }
    Json j = {
        {"version", 1},   {"gpsd", gpsd}, {"device", device}, {"remote", remote}, {"recoveryMs", recoveryMs},
        {"inputs", items}};
    j["remoteEnabled"] = remoteEnabled;
    j["gpsPriority"] = gpsPriority;
    j["remotePriority"] = remotePriority;
    auto tmp = path;
    tmp += ".tmp";
    std::ofstream out(tmp);
    out << j.dump(2);
    out.close();
    if (!out) return false;
    fs::rename(tmp, path);
    return true;
} catch (const std::exception&) {
    return false;
}
} // namespace helm::vessel
