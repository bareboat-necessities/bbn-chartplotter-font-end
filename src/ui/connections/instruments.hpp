/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once
#include "boat.hpp"

namespace helm::boat {
inline size_t aisCount(const traffic::Contacts& contacts) {
    // Radar uses MMSI zero and sorts before every vessel.
    const auto& tracks = contacts.tracks;
    return tracks.size() - std::distance(tracks.begin(), tracks.lower_bound({1}));
}

struct Instrument {
    Device device;
    const char* title;
    Icon icon;
};
inline constexpr Instrument instruments[]{
    {Device::gnss, "GNSS", Icon::sensor_gps_full},
    {Device::depth, "Depth sounder", Icon::depth},
    {Device::speed, "Speed transducer", Icon::speed},
    {Device::wind, "Wind transducer", Icon::wind},
    {Device::heading, "Heading / AHRS / INS", Icon::heading_n_up_proposal},
    {Device::ais, "AIS receiver", Icon::ais_target_activated_iec},
    {Device::autopilot, "Autopilot", Icon::command_autopilot},
};

struct Field {
    Q key;
    const char* label;
    const char* format; // Or "kn" and "m" for a value in the chosen unit.
    Device device() const { return key == Q::Count ? Device::ais : deviceFor(key); }
    bool installed(const Equipment& eq) const { return helm::dashboard::enabled(key, eq); }
};
// The first available field supplies the summary. All values are inspectable
// together and never become individual source settings.
inline constexpr Field fields[]{
    {Q::Position, "GPS position", ""},
    {Q::SpeedOverGroundKn, "Speed over ground", "kn"},
    {Q::CourseTrueDeg, "Course over ground", "%03.0f° T"},
    {Q::DepthTransducerM, "Depth", "m"},
    {Q::SpeedThroughWaterKn, "Speed through water", "kn"},
    {Q::ApparentWindKn, "Apparent wind", "kn"},
    {Q::ApparentWindDeg, "Wind angle", "%.0f°"},
    {Q::TrueWindKn, "True wind speed", "kn"},
    {Q::TrueWindAngleDeg, "True wind angle", "%.0f°"},
    {Q::TrueWindDeg, "True wind direction", "%03.0f° T"},
    {Q::TrueWindDirectionMagneticDeg, "Magnetic wind direction", "%03.0f° M"},
    {Q::HeadingTrueDeg, "True heading", "%05.1f° T"},
    {Q::HeadingMagneticDeg, "Magnetic heading", "%05.1f° M"},
    {Q::RateOfTurnDegS, "Rate of turn", "%.1f°/s"},
    {Q::RollDeg, "Roll", "%.1f°"},
    {Q::PitchDeg, "Pitch", "%.1f°"},
    {Q::Count, "AIS traffic", ""},
};
inline bool installed(Device d, const Equipment& eq) {
    if (d == Device::autopilot) return eq.autopilot;
    return std::ranges::any_of(fields, [&](Field f) { return f.device() == d && f.installed(eq); });
}
inline bool eligible(const State& state, Device d, unsigned source) {
    auto s = state.readings;
    if (!s || s->mode != vessel::Mode::live || Clock::now() - s->captured >= lifetime) return false;
    return std::ranges::any_of(fields, [&](Field f) {
        return qualifies(d, f.key) && f.installed(state.equipment) && s->eligible(source, f.key);
    });
}
struct Reading {
    std::string label, value, source, age;
    std::optional<size_t> receiver;
    bool available{}, derived{}, mixed{};
    std::string detail;
    std::string description() const { return available ? (derived ? detail : source) + " · " + age : ""; }
};
Reading reading(Field, const Preferences&, const Snapshot*, Clock::time_point, size_t targets);
Reading summary(Device, const Preferences&, const State&, Clock::time_point, size_t targets);
} // namespace helm::boat
