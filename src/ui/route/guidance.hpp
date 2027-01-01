/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include <chart_api/chart/navigation.hpp>
#include <chrono>
#include <format>
#include <string>

namespace chart::app {
namespace api = chart_api::chart;

// Both the chart console and the helm instruments describe the engine's leg.
inline std::string routeStatus(const api::RouteNavigationState& s) {
    if (s.completed) return "Complete";
    if (!s.distanceMeters) return "Fix lost";
    if (s.suspended) return "Paused";
    if (s.missed) return "Missed";
    if (s.offTrack) return "Off track";
    if (s.arrived) return "Arrived";
    if (s.validity != api::RouteValidity::current) return "Recheck passage";
    return s.reason.empty() ? "Tracking" : s.reason;
}

inline std::string routeClock(api::UtcTime calculated, api::UtcTime eta) {
    using namespace std::chrono;
    auto diff = floor<days>(eta) - floor<days>(calculated);
    auto time = std::format("{:%H:%M}", floor<minutes>(eta));
    if (diff.count()) time += std::format(" {:+}d", diff.count());
    return time;
}

inline std::string trackSide(api::TrackSide side) {
    return side == api::TrackSide::starboard ? "Starboard" : side == api::TrackSide::port ? "Port" : "";
}

inline bool sameLeg(const api::RouteNavigationState& reviewed, const api::RouteNavigationState& current) {
    return reviewed.route == current.route && reviewed.revision == current.revision && reviewed.leg == current.leg &&
           reviewed.waypointId == current.waypointId && reviewed.completed == current.completed;
}
} // namespace chart::app
