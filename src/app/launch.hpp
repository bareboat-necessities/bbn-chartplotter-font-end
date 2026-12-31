#pragma once

#include <chart_api/chart/options.hpp>
#ifndef CHART_API_CHART_CAMERA_ONLY
#include <chart_api/chart/tools/profile.hpp>
#endif
#include <span>
#include <string_view>

namespace helm {
struct Launch {
    chart_api::chart::StorageOptions storage;
#ifndef CHART_API_CHART_CAMERA_ONLY
    std::optional<chart_api::chart::setup::Profile> profile;
#endif
    bool setup{}, skipSetup{}, packsOverride{};
    bool radar{true}, demo{}, smoke{}, vulkanSmoke{};
};

Launch parseLaunch(std::span<const std::string_view> args);
} // namespace helm
