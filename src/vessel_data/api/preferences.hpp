/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "service.hpp"
#include <filesystem>
#include <map>

namespace helm::vessel {
struct Entry {
    Input input;
    bool enabled{};
    std::string name;
};
// A shared connection can carry multiple physical receivers.
struct GnssReceiver {
    unsigned connection{};
    std::string identity;
    auto operator<=>(const GnssReceiver&) const = default;
};
struct Antenna {
    // Signed distances from midships, centreline and waterline respectively.
    std::optional<double> forward, starboard, elevation;
    bool operator==(const Antenna&) const = default;
    bool valid() const;
};
GnssReceiver gpsdReceiver(const std::string& endpoint, const std::string& device);
GnssReceiver positionReceiver(const Snapshot&);

struct Preferences {
    std::string gpsd, device, remote;
    int recoveryMs{};
    bool remoteEnabled{};
    int gpsPriority{}, remotePriority{};
    DeviceSources preferred;
    std::vector<Entry> inputs;
    std::string gpsName, remoteName, disabledEndpoint;
    std::map<GnssReceiver, Antenna> antennas;
    Antenna antenna(const GnssReceiver&) const;
    void forgetAntennas(unsigned connection);
    std::string receiverName(size_t index) const;
    static bool host(std::string_view, bool udp = false);
    static bool server(std::string_view);
    static bool serialPort(const std::string&);
    static bool baud(int);
    static std::optional<Preferences> load(const std::filesystem::path&);
    bool save(const std::filesystem::path&) const;
    bool valid() const;
    bool supports(size_t index, Device) const;
    bool prefer(unsigned id, Device, const Snapshot&);
    bool calibrate(signalk_mini::ReceiverId, int cm, const Snapshot&);
    Options options(std::string endpoint, std::string pin) const;
};
} // namespace helm::vessel
