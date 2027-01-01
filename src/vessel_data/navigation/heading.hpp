/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once
#include <chrono>
#include <optional>

namespace helm::vessel {
struct Heading {
    std::optional<double> trueDegrees, variationEast;
    bool derived{};
};

// WMM2025 at zero ellipsoidal height, positive east.
std::optional<double> declination(double latitude, double longitude, std::chrono::system_clock::time_point);
} // namespace helm::vessel
