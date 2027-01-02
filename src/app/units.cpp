/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#include "app/units.hpp"
#ifndef CHART_API_CHART_CAMERA_ONLY
#include <chart_api/chart/distance.hpp>
#endif
#include <format>

namespace helm {
namespace {
Units chosen;
constexpr double foot = .3048;
} // namespace

const Units& units() { return chosen; }

void setUnits(const Units& next) {
    chosen = next;
#ifndef CHART_API_CHART_CAMERA_ONLY
    // The ruler, the routes and the object search write their own distances.
    chart_api::chart::setDistanceUnit(static_cast<chart_api::chart::DistanceUnit>(next.distance));
#endif
}

std::string Scale::text(double stored, int decimals) const {
    return std::format("{:.{}f} {}", show(stored), decimals, symbol);
}

std::string Scale::limit(double stored) const {
    if (factor == 1) return std::format("{:.6g} {}", stored, symbol);
    auto digits = std::format("{:.2f}", show(stored));
    while (digits.ends_with('0')) digits.pop_back();
    if (digits.ends_with('.')) digits.pop_back();
    return digits + " " + symbol;
}

Scale depthScale() {
    switch (chosen.depth) {
    case Units::Depth::feet: return {1 / foot, "ft", 15};
    case Units::Depth::fathoms: return {1 / (6 * foot), "fm", 3};
    default: return {1, "m", 5};
    }
}

Scale distanceScale() {
    switch (chosen.distance) {
    case Units::Distance::kilometres: return {1.852, "km"};
    case Units::Distance::statuteMiles: return {1852 / 1609.344, "mi"};
    default: return {1, "NM"};
    }
}

Scale speedScale() {
    switch (chosen.speed) {
    case Units::Speed::kilometresPerHour: return {1.852, "km/h", 4};
    case Units::Speed::milesPerHour: return {1852 / 1609.344, "mph", 3};
    default: return {1, "kn", 2};
    }
}

Scale lengthScale() { return chosen.feet ? Scale{1 / foot, "ft"} : Scale{1, "m"}; }
} // namespace helm
