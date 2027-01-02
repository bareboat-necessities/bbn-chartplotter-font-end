/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once

#include <chart_api/chart/queries.hpp>
#include <string>
#include <utility>
#include <vector>

// Chart objects in the words of a skipper, and in the order that matters to one.
namespace helm::charts {
namespace api = chart_api::chart;

enum class Rank { traffic, hazard, aid, point, line, area };

// One object that a tap or a search found.
struct Sighting {
    Rank rank{Rank::point};
    std::string title; // "Green can buoy 7, Fl G 4s"
    std::string note;  // What else counts at a glance: a depth, a clearance, the full name.
    std::vector<std::pair<std::string, std::string>> facts; // All the chart knows
    api::GeoPosition position;
    std::vector<std::uint8_t> shape; // WKB, to mark it on the chart
    double distance{};               // From the finger, in pixels
};

// A picked object and what the chart says about it.
struct Seen {
    api::Feature feature;
    api::PickedPoint at;
};

struct Place {
    api::GeoPosition position;
    std::string ground;            // "Depth 10–20 m below MLLW", "Land"
    std::vector<Sighting> objects; // The most important first. Depths and land are not among them.
    bool open() const { return objects.empty() || objects.front().rank == Rank::area; }
};

// Radii on the screen around the middle of a fingertip.
inline constexpr double fingerReach = 24, lineReach = 12, underFinger = 6;
// A light is charted on the very spot of what carries it.
inline constexpr double spotMetres = .3;

// The buoys, beacons and towers among these without a light. The chart may have one that it does not draw.
std::vector<api::PickedPoint> unlit(const std::vector<Seen>&);

Sighting describe(const Seen&);
Place describe(const std::vector<Seen>&, api::GeoPosition, bool raster);
// A depth or a height in the chosen unit, never deeper or higher than charted.
std::string depthText(double metres);
} // namespace helm::charts
