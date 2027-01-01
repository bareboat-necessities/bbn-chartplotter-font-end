#include "vessel_data/api/serial.hpp"
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <set>
#endif

namespace helm::vessel {
namespace fs = std::filesystem;
std::vector<std::string> serialPorts(const fs::path& root) {
    std::vector<std::string> ports;
#ifdef _WIN32
    char path[512];
    for (int i = 1; i <= 256; ++i) {
        auto port = "COM" + std::to_string(i);
        if (QueryDosDeviceA(port.c_str(), path, sizeof path)) ports.push_back(port);
    }
#else
    std::set<dev_t> seen;
    auto scan = [&](const fs::path& dir, bool byId) {
        std::vector<std::string> candidates;
        std::error_code error;
        for (fs::directory_iterator it(dir, error), end; !error && it != end; it.increment(error)) {
            auto file = it->path().filename().string();
            if (byId || file.starts_with("ttyUSB") || file.starts_with("ttyACM") ||
                file.starts_with("ttyS") || file.starts_with("ttyAMA") || file.starts_with("serial0") ||
                file.starts_with("rfcomm"))
                candidates.push_back(it->path().string());
        }
        std::ranges::sort(candidates);
        for (const auto& path : candidates) {
            struct stat info{};
            if (::stat(path.c_str(), &info) == 0 && S_ISCHR(info.st_mode) && seen.insert(info.st_rdev).second)
                ports.push_back(path);
        }
    };
    scan(root / "serial/by-id", true);
    scan(root, false);
#endif
    return ports;
}

std::string stablePort(const std::string& path, const fs::path& root) {
#ifndef _WIN32
    const auto byId = root / "serial/by-id";
    if (fs::path(path).parent_path() != root) return path;
    for (const auto& candidate : serialPorts(root)) {
        if (fs::path(candidate).parent_path() != byId) break;
        std::error_code error;
        if (fs::equivalent(candidate, path, error)) return candidate;
    }
#endif
    return path;
}

std::string portLabel(const std::string& path) {
    auto name = fs::path(path).filename().string();
#ifndef _WIN32
    if (fs::path(path).parent_path().filename() == "by-id") {
        if (name.starts_with("usb-")) name.erase(0, 4);
        if (auto pos = name.rfind("-if"); pos != std::string::npos && pos > 0) name.resize(pos);
        std::replace(name.begin(), name.end(), '_', ' ');
    }
#endif
    return name;
}
} // namespace helm::vessel
