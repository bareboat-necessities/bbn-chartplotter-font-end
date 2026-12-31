#pragma once

#include <chart_api/chart/options.hpp>
#include <span>
#include <string_view>

namespace helm {
struct Launch {
    chart_api::chart::StorageOptions storage;
    bool radar{true}, demo{}, smoke{}, vulkanSmoke{};
};

Launch parseLaunch(std::span<const std::string_view> args);
} // namespace helm
