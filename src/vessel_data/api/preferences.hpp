#pragma once
#include "service.hpp"
#include <filesystem>

namespace helm::vessel {
struct Entry {
    Input input;
    bool enabled{};
    std::string name;
};
struct Preferences {
    std::string gpsd, device, remote;
    int recoveryMs{};
    bool remoteEnabled{};
    int gpsPriority{}, remotePriority{};
    std::vector<Entry> inputs;
    std::string gpsName, remoteName, disabledEndpoint;
    std::string receiverName(size_t index) const;
    static bool host(std::string_view, bool udp = false);
    static bool server(std::string_view);
    static bool serialPort(const std::string&);
    static bool baud(int);
    static std::optional<Preferences> load(const std::filesystem::path&);
    bool save(const std::filesystem::path&) const;
    bool valid() const;
    Options options(std::string endpoint, std::string pin) const;
};
} // namespace helm::vessel
