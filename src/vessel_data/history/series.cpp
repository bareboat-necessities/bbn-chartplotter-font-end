/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "vessel_data/api/history.hpp"
#include <algorithm>
#include <cmath>

namespace helm::vessel {
using namespace std::chrono;

void Series::add(Sample sample, microseconds retention, microseconds interval) {
    if (retention < 0us) return;
    if (!points.empty() && sample.time < points.back().time) points.clear();
    if (!points.empty() && points.back().receiver != sample.receiver) interrupt();
    sample.segment = segment;
    if (!points.empty() && sample.time == points.back().time) points.pop_back();
    // Preserve the most recent point between downsampled points.
    if (points.size() > 1 && points[points.size() - 2].segment == segment &&
        points.back().time - points[points.size() - 2].time < interval)
        points.pop_back();
    points.push_back(sample);
    while (points.size() > 4096 || points.front().time + retention < sample.time)
        points.pop_front();
}

std::optional<Sample> Series::at(microseconds time, microseconds gap, Q quantity) const {
    auto right =
        std::lower_bound(points.begin(), points.end(), time, [](auto& p, auto t) { return p.time < t; });
    if (right == points.end()) return {};
    if (right->time == time) return *right;
    if (right == points.begin()) return {};
    const auto& left = *std::prev(right);
    auto span = right->time - left.time;
    if (span > gap || left.segment != right->segment) return {};
    double f = double((time - left.time).count()) / span.count();
    auto arc = [&](double a, double b) { return std::remainder(a + f * std::remainder(b - a, 360.), 360.); };
    Sample result = left;
    result.time = time;
    switch (quantity) {
    case Q::HeadingTrueDeg:
    case Q::HeadingMagneticDeg:
    case Q::CourseTrueDeg:
    case Q::TrueWindDirectionDeg:
    case Q::TrueWindDirectionMagneticDeg:
        result.value = arc(left.value, right->value);
        if (result.value < 0) result.value += 360;
        break;
    case Q::TrueWindAngleDeg:
    case Q::ApparentWindDeg:
    case Q::RollDeg:
        result.value = arc(left.value, right->value);
        break;
    case Q::FixType:
    case Q::FixQuality:
    case Q::SatellitesUsed:
        return {};
    default:
        result.value = std::lerp(left.value, right->value, f);
        if (quantity == Q::Position) result.longitude = arc(left.longitude, right->longitude);
    }
    return result;
}
} // namespace helm::vessel
