/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#include "app/preferences.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <nlohmann/json.hpp>

namespace helm {
namespace {
using Json = nlohmann::json;
using Words = std::array<const char*, 3>;
constexpr Words depths{"m", "ft", "fathoms"}, distances{"nm", "km", "mi"}, speeds{"kn", "km/h", "mph"};

template <class T> T pick(const Json& json, const char* key, const Words& words) {
    const auto it = json.find(key);
    if (it == json.end()) return T{};
    const auto found = std::ranges::find_if(words, [&](const char* word) { return *it == word; });
    return found == words.end() ? T{} : static_cast<T>(found - words.begin());
}
} // namespace

Units readUnits(const Json& json) {
    return {.depth = pick<Units::Depth>(json, "depth", depths),
            .distance = pick<Units::Distance>(json, "distance", distances),
            .speed = pick<Units::Speed>(json, "speed", speeds),
            .feet = json.value("dimensions", Json()) == "ft"};
}

void writeUnits(Json& json, const Units& units) {
    json["depth"] = depths[size_t(units.depth)];
    json["distance"] = distances[size_t(units.distance)];
    json["speed"] = speeds[size_t(units.speed)];
    json["dimensions"] = units.feet ? "ft" : "m";
    json["custom"] = true; // The wizard shows them one by one, not as one of its sets.
}

HelmSettings HelmSettings::load(const std::filesystem::path& path) try {
    HelmSettings result;
    if (path.empty() || !std::filesystem::exists(path)) return result;
    const auto json = Json::parse(std::ifstream(path));
    if (json.at("version") != 1) return result;
    result.symbolScale = std::clamp(json.value("symbolScale", 1.), 1., 4.);
    if (json.contains("units")) result.units = readUnits(json.at("units"));
    return result;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Ignoring %s: %s\n", path.string().c_str(), error.what());
    return {};
}

bool HelmSettings::save(const std::filesystem::path& path) const try {
    if (path.empty()) return false;
    Json json{{"version", 1}, {"symbolScale", symbolScale}};
    if (units) writeUnits(json["units"], *units);
    auto stage = path;
    stage += ".tmp";
    std::ofstream out(stage);
    out << json.dump(2) << '\n';
    out.close();
    if (!out) return false;
    std::filesystem::rename(stage, path);
    return true;
} catch (const std::exception&) {
    return false;
}
} // namespace helm
