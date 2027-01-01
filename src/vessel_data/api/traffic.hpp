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
struct Target {
    int32_t mmsi;
    std::string name;
    std::optional<TrackPoint> position;
    std::optional<double> speedKn, courseDeg, headingDeg;
    uint64_t dynamicUs{}, staticUs{};
    bool remote{}, stale{};
    std::vector<TrackPoint> trail;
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
