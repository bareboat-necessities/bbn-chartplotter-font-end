/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once

#include <chart_api/chart/indicators.hpp>
#include <chart_api/chart/layers.hpp>
#include <map>
#include <string>
#include <vector>

// What the chart window is really showing, in the terms a skipper needs.
// Built from the engine's own records and never from what was asked for.
namespace helm::charts {
namespace api = chart_api::chart;
using ::chart::SoundingUnit;
using ::chart::navigation::ZoomLevel;

enum class Coverage {
    unknown,  // No chart renderer in this session.
    loading,  // Nothing detailed yet, but it is on its way.
    detailed, // At least one nautical chart is on the screen.
    basemap,  // Only the basemap is. It carries no depths and no dangers.
    hidden,   // The user switched nautical charts off.
    limited,  // Dropped for lack of memory.
    failed
};

// One reading of the engine after an update.
struct Scene {
    std::vector<api::ChartEntry> stack; // Under the center of the view only.
    std::vector<api::PaintedChart> painted; // Across the view, bottom first.
    std::vector<std::string> pending;
    api::LayerStatus nautical{false, false, api::VisibilityReason::noData};
    bool soundings = true; // Drawn in the selected unit when a chart has any.
    SoundingUnit unit{};
    double displayed{}; // Scale denominator of the view.
    bool world{}, attached{};
};

struct Status {
    Coverage coverage{};
    std::string id, name; // The chart on top at the center, if there is one.
    std::string failure;
    unsigned native{};
    double displayed{}, factor{}; // Magnification of that chart beyond its own scale.
    bool approximate{}; // A scan or a survey without a compilation scale.
    bool world{};
    ZoomLevel zoom{};
    std::string_view units; // As Units::label() gives it. Empty without any depths.
    std::string edition, update, issued;
    size_t pending{};
    bool basic{}; // Drawn without the IHO symbols.
    bool operator==(const Status&) const = default;
};

class Watch {
  public:
    // Returns whether anything on display changed.
    bool update(const Scene&);
    const Status& status() const { return now; }

    void failed(const std::string& chart, const std::string& reason);
    void ready(const std::string& chart);
    void restarted() { failures.clear(); }

  private:
    Status now;
    std::map<std::string, std::string> failures; // An empty key is a failure of the whole request.
};

// "US5NY1CM" for "file:/media/US5NY1CM.000", and as it is without a path.
std::string shortName(const std::string& id);
// 1:20 000, rounded to what a person can use.
std::string scaleText(double denominator);
} // namespace helm::charts
