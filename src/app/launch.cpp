/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "app/launch.hpp"

#ifdef CHART_API_CHART_CAMERA_ONLY
#include <nlohmann/json.hpp>
#endif
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>

namespace helm {
namespace {
namespace fs = std::filesystem;

fs::path utf8Path(std::string_view text) {
    return std::u8string_view(reinterpret_cast<const char8_t*>(text.data()), text.size());
}

#ifdef CHART_API_CHART_CAMERA_ONLY
fs::path viewerProfile() {
    fs::path base;
#ifdef _WIN32
    if (auto dir = _wgetenv(L"APPDATA")) base = dir;
#else
    if (auto dir = std::getenv("XDG_CONFIG_HOME"); dir && fs::path(dir).is_absolute())
        base = dir;
    else if (auto home = std::getenv("HOME"); home && *home)
        base = fs::path(home) / ".config";
#endif
    return base.empty() ? fs::path{} : base / "bbn-chartplotter" / "config.json";
}

// Read only the viewer's pack location. The engine resolves the default cache
// and its packs/ subdirectory, and the helm draws nothing but installed packs.
fs::path savedPacks(fs::path file) {
    if (file.empty()) return {};
    if (!fs::exists(file)) file += ".tmp";
    if (!fs::exists(file)) return {};
    std::ifstream input(file, std::ios::binary);
    const auto profile = nlohmann::json::parse(input);
    if (profile.value("schemaVersion", 1) != 1 || !profile.contains("setup") ||
        !profile.at("setup").value("completed", false))
        return {};
    if (!profile.contains("storage")) return {};
    return utf8Path(profile.at("storage").value("packDirectory", ""));
}
#endif
} // namespace

Launch parseLaunch(std::span<const std::string_view> args) {
    Launch launch;
    auto& equipment = launch.equipment;
    fs::path profile;
    for (size_t i = 0; i < args.size(); ++i) {
        const auto input = args[i];
        const auto key = input.substr(0, input.find('='));
        auto argument = [&]() -> std::string_view {
            if (key != input) return input.substr(key.size() + 1);
            if (i + 1 < args.size() && !args[i + 1].starts_with("--")) return args[++i];
            return {};
        };
        auto path = [&]() {
            const auto value = argument();
            if (value.empty()) throw std::invalid_argument(std::string(key) + " requires a path");
            return utf8Path(value);
        };
        if (key == "--cache-dir") launch.storage.cacheDirectory = path();
        else if (key == "--packs-dir") launch.storage.packDirectory = path();
        else if (key == "--record") launch.record = path();
        else if (key == "--replay") launch.replay = path();
        else if (key == "--config") profile = path();
        else if (auto field = std::ranges::find(alarms::Limits::fields, key, &alarms::Limits::Definition::option);
                 field != std::end(alarms::Limits::fields)) {
            const auto index = field - alarms::Limits::fields;
            auto value = alarms::Limits::parse(index, argument());
            if (!value) throw std::invalid_argument(std::string(key) + " requires a positive value up to " +
                std::to_string(int(field->maximum)) + " " + field->unit +
                (index == alarms::Limits::depth ? " or off" : ""));
            launch.alarmOverrides[index] = *value;
        }
        else if (input == "--fullscreen") launch.fullscreen = true;
        else if (key == "--page") {
            const auto page = argument();
            if (page == "chart") launch.page = Page::chart;
            else if (page == "gauges") launch.page = Page::gauges;
            else if (page == "data" || page == "numeric") launch.page = Page::data;
            else throw std::invalid_argument("--page requires chart, gauges, data or numeric");
        }
#ifndef CHART_API_CHART_CAMERA_ONLY
        else if (input == "--setup") launch.setup = true;
#endif
        else if (input == "--skip-setup") launch.skipSetup = true;
        else if (input == "--no-autopilot") equipment.autopilot = false;
        else if (input == "--no-wind-sensor" || input == "--no-wind") equipment.windSensor = false;
        else if (input == "--no-speed-through-water" || input == "--no-stw") equipment.speedThroughWater = false;
        else if (input == "--no-compass" || input == "--no-heading") equipment.compass = false;
        else if (input == "--no-attitude") equipment.attitude = false;
        else if (input == "--no-engine-rpm" || input == "--no-rpm") equipment.engineRpm = false;
        else if (input == "--no-oil-pressure") equipment.oilPressure = false;
        else if (input == "--no-radar") equipment.radar = false;
        else if (input == "--no-fuel-gauge" || input == "--no-fuel") equipment.fuelGauge = false;
        else if (input == "--demo") launch.demo = true;
        else if (input == "--smoke-test") launch.smoke = true;
        else if (input == "--vulkan-smoke-test") launch.vulkanSmoke = true;
        else throw std::invalid_argument("Unknown option: " + std::string(input));
    }
    if (launch.skipSetup && launch.setup) throw std::invalid_argument("Choose --setup or --skip-setup");
    if (!launch.replay.empty()) {
        if (launch.demo || !launch.record.empty())
            throw std::invalid_argument("--replay cannot be combined with --demo or --record");
        equipment.radar = equipment.autopilot = false;
    }
    launch.packsOverride = !launch.storage.packDirectory.empty();
    try {
#ifdef CHART_API_CHART_CAMERA_ONLY
        if (!launch.packsOverride)
            launch.storage.packDirectory = savedPacks(profile.empty() ? viewerProfile() : profile);
#else
        namespace setup = chart_api::chart::setup;
        auto loaded = setup::Profile::read(profile.empty() ? setup::defaultFile() : profile);
        if (loaded.complete() && !launch.packsOverride)
            launch.storage.packDirectory = setup::path(loaded.data.at("storage").value("packDirectory", ""));
        launch.profile = std::move(loaded);
#endif
    } catch (const std::exception& e) {
        if (launch.setup) throw;
        std::fprintf(stderr, "Cannot read viewer profile, using cache defaults: %s\n", e.what());
    }
    return launch;
}
} // namespace helm
