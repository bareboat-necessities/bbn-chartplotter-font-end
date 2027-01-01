/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#pragma once
#include <chart_api/chart/geographic.hpp>
#include <optional>
#include <string_view>

namespace helm::traffic {
using chart_api::chart::GeoPoint;
inline constexpr double maximumAge = 30; // seconds, inclusive
struct Vector { double east, north; };
struct Motion {
    std::optional<GeoPoint> position;
    std::optional<double> knots, courseTrue;
    double positionAge{}, speedAge{}, courseAge{}; // seconds before the evaluation instant
};
enum class Reason { available, position, stale, motion, parallel, past, range, latitude, horizon };
struct Approach {
    Reason reason = Reason::position;
    std::optional<double> distance, seconds;
};
struct Encounter {
    std::optional<double> range, bearing;
    Approach approach;
};
struct Limits {
    double close = 0.1 * 1852, cpa = 0.5 * 1852, horizon = 15 * 60;
};
struct Risk {
    bool nearNow{}, approaching{}, rangeLost{}, predictionLost{};
    bool uncertain() const { return rangeLost || predictionLost; }
    void update(const Encounter&, Limits);
};
Approach closest(Vector r, Vector v);
Encounter calculate(const Motion& boat, const Motion& contact);
std::string_view description(Reason);
} // namespace helm::traffic
