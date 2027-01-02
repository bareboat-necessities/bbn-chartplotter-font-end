/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once
#include <chart_api/chart/options.hpp>
#include <optional>
#include <string>

namespace helm {
// What the interface shows. Files, alarms and calculations stay in metres,
// nautical miles and knots.
struct Units {
    using Depth = chart_api::chart::Units;
    enum class Distance { nauticalMiles, kilometres, statuteMiles };
    enum class Speed { knots, kilometresPerHour, milesPerHour };
    Depth depth{};
    Distance distance{};
    Speed speed{};
    bool feet{}; // Boat dimensions and clearances.
    bool operator==(const Units&) const = default;
};

// A shown value is the stored value times the factor.
struct Scale {
    double factor = 1;
    const char* symbol = "";
    double tick = 1; // A round step for the scale of a gauge.
    double show(double stored) const { return stored * factor; }
    double store(double shown) const { return shown / factor; }
    std::string text(double stored, int decimals = 1) const; // "3.2 m"
    std::string limit(double stored) const;                  // As many digits as it needs, at most two.
};

// One choice for the whole process, like the language.
const Units& units();
void setUnits(const Units&);
Scale depthScale();    // From metres.
Scale distanceScale(); // From nautical miles.
Scale speedScale();    // From knots.
Scale lengthScale();   // From metres, for the boat.
} // namespace helm
