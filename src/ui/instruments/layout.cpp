/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#include "layout.hpp"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace helm::dashboard {
namespace {
using Json = nlohmann::json;
namespace fs = std::filesystem;

// Storage IDs do not depend on enum values, translations or the order of this list.
constexpr Instrument items[]{
    {Q::SpeedOverGroundKn, "sog", "Speed over ground", "SOG", "kn", 1, Dial::speed},
    {Q::CourseTrueDeg, "cog", "Course over ground", "COG", "°T", 0, Dial::course, true},
    {Q::SpeedThroughWaterKn, "stw", "Speed through water", "STW", "kn", 1, Dial::speed},
    {Q::DepthTransducerM, "depth", "Depth", "DEPTH", "m", 1, Dial::depth},
    {Q::HeadingTrueDeg, "hdt", "True heading", "HEADING", "°T", 0, Dial::compass, true},
    {Q::HeadingMagneticDeg, "hdm", "Magnetic heading", "HEADING", "°M", 0, Dial::compass, true},
    {Q::ApparentWindKn, "aws", "Apparent wind", "APP WIND", "kn", 1, Dial::wind},
    {Q::TrueWindKn, "tws", "True wind speed", "TRUE WIND", "kn", 1, Dial::wind},
    {Q::ApparentWindDeg, "awa", "Apparent wind angle", "AWA", "°", 0},
    {Q::TrueWindAngleDeg, "twa", "True wind angle", "TWA", "°", 0},
    {Q::TrueWindDeg, "twd", "True wind direction", "WIND DIR", "°T", 0, Dial::none, true},
    {Q::TrueWindDirectionMagneticDeg, "mwd", "Magnetic wind direction", "WIND DIR", "°M", 0, Dial::none, true},
    {Q::RateOfTurnDegS, "rot", "Rate of turn", "TURN", "°/min", 1, Dial::turn},
    {Q::RollDeg, "roll", "Roll", "ROLL", "°", 1, Dial::heel},
    {Q::PitchDeg, "pitch", "Pitch", "PITCH", "°", 1, Dial::horizon},
    {Q::HorizontalAccuracyM, "accuracy", "Horizontal accuracy", "GNSS ACC", "m", 1},
    {Q::Hdop, "hdop", "Horizontal dilution", "HDOP", "", 1},
    {Q::SatellitesUsed, "satellites", "Satellites used", "SAT USED", "", 0},
    {Q::VerticalSpeedMs, "vertical-speed", "Vertical speed", "VERT SPD", "m/s", 1},
    {Q::MagneticDeviationDeg, "deviation", "Magnetic deviation", "DEVIATION", "°", 1},
    {Q::MagneticVariationDeg, "variation", "Magnetic variation", "VARIATION", "°", 1},
};

bool valid(const std::vector<Q>& slots, bool numeric) {
    if (slots.empty() || slots.size() > (numeric ? Layout::maxNumbers : Layout::maxGauges)) return false;
    for (auto q : slots) {
        const auto item = std::ranges::find(items, q, &Instrument::key);
        if (item == std::end(items) || (!numeric && item->dial == Dial::none) ||
            std::ranges::count(slots, q) != 1)
            return false;
    }
    return true;
}
} // namespace

std::span<const Instrument> catalog() { return items; }

const Instrument& definition(Q key) {
    const auto item = std::ranges::find(items, key, &Instrument::key);
    if (item == std::end(items)) throw std::invalid_argument("Unknown instrument");
    return *item;
}

Scale scale(Q key) {
    if (key == Q::DepthTransducerM) return depthScale();
    const auto* unit = definition(key).unit;
    return std::string_view(unit) == "kn" ? speedScale() : Scale{1, unit};
}

bool enabled(Q q, const Equipment& eq) {
    if (q == Q::RollDeg || q == Q::PitchDeg) return eq.attitude;
    switch (vessel::deviceFor(q)) {
    case vessel::Device::wind: return eq.windSensor;
    case vessel::Device::heading: return eq.compass;
    case vessel::Device::speed: return eq.speedThroughWater;
    default: return true;
    }
}

std::vector<Q> Layout::visible(bool numeric, const Equipment& eq) const {
    auto result = numeric ? numbers : gauges;
    std::erase_if(result, [&](Q key) { return !enabled(key, eq); });
    if (result.empty()) result.push_back(Q::SpeedOverGroundKn);
    return result;
}

std::optional<Layout> Layout::load(const fs::path& path) try {
    Layout layout;
    if (path.empty() || !fs::exists(path)) return layout;
    if (fs::file_size(path) > 4096) return {};
    std::ifstream input(path);
    const auto json = Json::parse(input);
    if (json.at("version") != 1) return {};
    auto read = [&](const Json& ids, std::vector<Q>& slots, bool numeric) {
        if (!ids.is_array()) return false;
        slots.clear();
        for (const auto& id : ids) {
            const auto item = std::ranges::find_if(items, [&](const auto& i) { return id == i.id; });
            if (item == std::end(items)) return false;
            slots.push_back(item->key);
        }
        return valid(slots, numeric);
    };
    if (!read(json.at("gauges"), layout.gauges, false) || !read(json.at("numbers"), layout.numbers, true))
        return {};
    return layout;
} catch (const std::exception&) {
    return {};
}

bool Layout::save(const fs::path& path) const try {
    if (!valid(gauges, false) || !valid(numbers, true)) return false;
    if (path.empty()) return true; // In-memory sessions.
    Json json{{"version", 1}};
    for (auto key : gauges) json["gauges"].push_back(definition(key).id);
    for (auto key : numbers) json["numbers"].push_back(definition(key).id);
    auto tmp = path;
    tmp += ".tmp";
    std::ofstream out(tmp);
    out << json.dump(2) << '\n';
    out.close();
    if (!out) return false;
    fs::rename(tmp, path);
    return true;
} catch (const std::exception&) {
    return false;
}
} // namespace helm::dashboard
