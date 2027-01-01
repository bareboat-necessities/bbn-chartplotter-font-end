/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once
#include <signalk_mini/navigation.hpp>
#include <array>
#include <cstddef>

namespace helm::vessel {
using Q = signalk_mini::Quantity;
// AIS aggregates traffic from all inputs. The pilot has no live input yet.
enum class Device { gnss, depth, speed, wind, heading, ais, autopilot, none };
inline constexpr std::array deviceKeys{"gnss", "depth", "speed", "wind", "heading"};
static_assert(deviceKeys.size() == size_t(Device::ais));
constexpr bool selectable(Device d) { return size_t(d) < deviceKeys.size(); }

constexpr bool matchesSource(unsigned configured, unsigned source) {
    return configured == source || (configured == 200 && source >= 200 && source < 212);
}

// Each preference is a stable connection ID, or zero for automatic selection.
struct DeviceSources {
    std::array<signalk_mini::SourceId, deviceKeys.size()> ids{};
    unsigned operator[](Device d) const { return selectable(d) ? ids[size_t(d)] : 0; }
    void forget(unsigned id) {
        for (auto& source : ids)
            if (source == id) source = 0;
    }
    bool operator==(const DeviceSources&) const = default;
};

constexpr Device deviceFor(Q q) {
    switch (q) {
    case Q::Position:
    case Q::SpeedOverGroundKn:
    case Q::CourseTrueDeg:
    case Q::HorizontalAccuracyM:
    case Q::FixQuality:
    case Q::FixType:
    case Q::VerticalSpeedMs:
    case Q::Hdop:
    case Q::SatellitesUsed:
        return Device::gnss;
    case Q::DepthTransducerM:
    case Q::DepthOffsetM:
    case Q::DepthKeelM:
    case Q::DepthSurfaceM:
        return Device::depth;
    case Q::SpeedThroughWaterKn:
        return Device::speed;
    case Q::ApparentWindDeg:
    case Q::ApparentWindKn:
    case Q::TrueWindDeg:
    case Q::TrueWindKn:
    case Q::TrueWindAngleDeg:
    case Q::TrueWindDirectionMagneticDeg:
        return Device::wind;
    case Q::HeadingTrueDeg:
    case Q::HeadingMagneticDeg:
    case Q::MagneticVariationDeg:
    case Q::MagneticDeviationDeg:
    case Q::RateOfTurnDegS:
    case Q::RollDeg:
    case Q::PitchDeg:
        return Device::heading;
    case Q::Count:
        return Device::none;
    }
    return Device::none;
}

// Auxiliary fields alone do not demonstrate a usable instrument.
constexpr bool qualifies(Device d, Q q) {
    if (d == Device::gnss) return q == Q::Position;
    if (d == Device::depth) return q == Q::DepthTransducerM;
    return selectable(d) && deviceFor(q) == d && q != Q::MagneticVariationDeg && q != Q::MagneticDeviationDeg;
}
} // namespace helm::vessel
