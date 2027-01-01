/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include <cstdint>
#include <string>
#include <optional>
#include <vector>
#include <memory>

namespace helm::vessel {
struct TrackPoint {
    double latitude, longitude;
    uint64_t timeUs;
};
enum class Kind { unknown, classA, classB, base, aid, physicalAid, virtualAid, aircraft, sart, mob, epirb };
enum class Beacon { none, test, uncertain, active };
struct Activation {
    Beacon state{};
    uint64_t timeUs{};
    bool operator==(const Activation&) const = default;
};
struct Details {
    Activation evidence;
    Activation activation() const;
    Kind kind{};
    std::string callSign, destination, safety;
    std::optional<int> imo, shipType, status, aidType;
    std::optional<bool> highAccuracy, raim;
    std::optional<double> turnDegMin, lengthM, beamM;
    uint64_t speedUs{}, courseUs{}, headingUs{}, statusUs{}, turnUs{}, safetyUs{}, seenUs{};
    unsigned positionSource{}, nameSource{}, safetySource{};
    int32_t safetyDestination{};
    // Bit order matches Mini's AisField. Never infer local motion ownership
    // from a name or a different receiver's most recent message.
    uint16_t remoteMask{};
    std::vector<uint8_t> remoteSources;
    bool operator==(const Details&) const = default;
};
struct Target {
    int32_t mmsi;
    std::string name;
    std::optional<TrackPoint> position;
    std::optional<double> speedKn, courseDeg, headingDeg;
    uint64_t dynamicUs{}, staticUs{};
    bool remote{}, stale{};
    std::vector<TrackPoint> trail;
    Details details;
};
struct TargetChange {
    int32_t mmsi;
    std::shared_ptr<const Target> target; // null removes the overlay
};
struct TrafficUpdate {
    bool reset{};
    std::vector<TargetChange> changes;
};
} // namespace helm::vessel
