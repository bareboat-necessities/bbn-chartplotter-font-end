#pragma once
#include "service.hpp"
#include <filesystem>

namespace helm::vessel {
struct Entry {
    Input input;
    bool enabled{};
};
struct Preferences {
    std::string gpsd, device, remote;
    int recoveryMs{};
    bool remoteEnabled{};
    int gpsPriority{}, remotePriority{};
    std::vector<Entry> inputs;
    static std::optional<Preferences> load(const std::filesystem::path&);
    bool save(const std::filesystem::path&) const;
    bool valid() const;
    Options options(std::string endpoint, std::string pin) const;
};
} // namespace helm::vessel
