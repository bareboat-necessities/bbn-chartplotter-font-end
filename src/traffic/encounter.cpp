/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "encounter.hpp"
#include <chart_api/chart/coordinates.hpp>
#include <cmath>
#include <numbers>

namespace helm::traffic {
namespace {
#ifndef CHART_API_CHART_CAMERA_ONLY
constexpr double maximumAge = 30;
bool fresh(double age) { return age >= 0 && age <= maximumAge; }
bool position(const Motion& m) {
    return m.position && std::abs(m.position->latitude) <= 90 && std::abs(m.position->longitude) <= 180;
}
Vector polar(double length, double degrees) {
    const auto radians = degrees * std::numbers::pi / 180;
    return {length * std::sin(radians), length * std::cos(radians)};
}
std::optional<Vector> velocity(const Motion& m) {
    if (!m.knots || !(*m.knots >= 0 && *m.knots <= 150) || !fresh(m.speedAge)) return {};
    if (*m.knots == 0) return Vector{};
    if (!m.courseTrue || !(*m.courseTrue >= 0 && *m.courseTrue < 360) || !fresh(m.courseAge)) return {};
    return polar(*m.knots * 1852 / 3600, *m.courseTrue);
}
GeoPoint advance(const Motion& m) {
    if (*m.knots == 0 || m.positionAge == 0) return *m.position;
    return ::chart::geodesicDirect(*m.position, *m.courseTrue, m.positionAge * *m.knots * 1852 / 3600);
}
#endif
}

Approach closest(Vector r, Vector v) {
    const double squared = v.east * v.east + v.north * v.north;
    if (!std::isfinite(squared) || squared < .01) return {Reason::parallel};
    const double seconds = -(r.east * v.east + r.north * v.north) / squared;
    if (!std::isfinite(seconds)) return {Reason::motion};
    if (seconds < 0) return {Reason::past};
    if (seconds > 3600) return {Reason::horizon};
    return {Reason::available, std::hypot(r.east + seconds * v.east, r.north + seconds * v.north), seconds};
}

Encounter calculate(const Motion& boat, const Motion& target) {
#ifdef CHART_API_CHART_CAMERA_ONLY
    return {};
#else
    if (!position(boat) || !position(target)) return {};
    if (!fresh(boat.positionAge) || !fresh(target.positionAge))
        return {{}, {}, {Reason::stale}};
    const auto a = velocity(boat), b = velocity(target);
    const auto here = a ? advance(boat) : *boat.position;
    const auto there = b ? advance(target) : *target.position;
    const auto line = ::chart::geodesicInverse(here, there);
    Encounter result{line.distanceMetres};
    if (line.distanceMetres > 0) result.bearing = line.initialBearingDegrees;
    if (!a || !b) result.approach.reason = Reason::motion;
    else if (std::abs(here.latitude) >= 80 || std::abs(there.latitude) >= 80)
        result.approach.reason = Reason::latitude;
    else if (line.distanceMetres > 20 * 1852) result.approach.reason = Reason::range;
    else result.approach = closest(polar(line.distanceMetres, line.initialBearingDegrees),
                                   {b->east - a->east, b->north - a->north});
    return result;
#endif
}

void Risk::update(const Encounter& e, Limits limits) {
    rangeLost = nearNow && !e.range;
    predictionLost = false;
    if (e.range) nearNow = *e.range <= limits.close * (nearNow ? 1.1 : 1.);
    const auto& a = e.approach;
    if (a.distance && a.seconds) {
        const auto margin = approaching ? 1.1 : 1.;
        approaching = *a.distance <= limits.cpa * margin && *a.seconds <= limits.horizon * margin;
    } else if (a.reason == Reason::past || a.reason == Reason::horizon || a.reason == Reason::parallel)
        approaching = false;
    else predictionLost = approaching;
}

std::string_view description(Reason reason) {
    switch (reason) {
    case Reason::available: return "Local estimate";
    case Reason::position: return "No registered fix";
    case Reason::stale: return "Stale fix";
    case Reason::motion: return "Motion unavailable";
    case Reason::parallel: return "Low relative speed";
    case Reason::past: return "Past CPA";
    case Reason::range: return "Beyond 20 NM";
    case Reason::latitude: return "High latitude";
    case Reason::horizon: return "Beyond 60 min";
    }
    return "Unavailable";
}
} // namespace helm::traffic
