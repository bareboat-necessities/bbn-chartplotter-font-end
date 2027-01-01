/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once

#include <chart_api/chart/options.hpp>
#ifndef CHART_API_CHART_CAMERA_ONLY
#include <chart_api/chart/tools/profile.hpp>
#endif
#include "traffic/encounter.hpp"
#include <span>
#include <string_view>

namespace helm {
enum class Page { home, chart, gauges, data, radar };

// Session-only hardware choices. GPS is always part of the helm.
struct Equipment {
    bool autopilot{true}, windSensor{true}, speedThroughWater{true}, compass{true}, attitude{true};
    bool engineRpm{true}, oilPressure{true}, radar{true}, fuelGauge{true};
    bool operator==(const Equipment&) const = default;
};

struct Launch {
    chart_api::chart::StorageOptions storage;
#ifndef CHART_API_CHART_CAMERA_ONLY
    std::optional<chart_api::chart::setup::Profile> profile;
#endif
    bool setup{}, skipSetup{}, packsOverride{};
    Equipment equipment;
    Page page = Page::home;
    bool fullscreen{};
    bool demo{}, smoke{}, vulkanSmoke{};
    std::filesystem::path record, replay;
    double shallowMetres{};
    traffic::Limits encounters;
};

Launch parseLaunch(std::span<const std::string_view> args);
} // namespace helm
