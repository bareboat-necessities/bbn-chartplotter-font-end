/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/
#include "limits.hpp"
#include <charconv>
#include <fstream>
#include <nlohmann/json.hpp>
#ifndef CHART_API_CHART_CAMERA_ONLY
#include <chart_api/chart/durable_file.hpp>
#endif

namespace helm::alarms {
namespace fs = std::filesystem;
namespace {
bool valid(size_t i, double n) {
    return i < Limits::count && n > 0 && n <= Limits::fields[i].maximum;
}
}

std::optional<double> Limits::parse(size_t i, std::string_view text) {
    if (i == depth && text == "off") return 0;
    if (text.empty()) return {};
    double value{};
    const auto end = text.data() + text.size();
    const auto [last, error] = std::from_chars(text.data(), end, value);
    if (last != end || error != std::errc{} || !valid(i, value)) return {};
    return value;
}

Limits Limits::effective(const Overrides& overrides) const {
    auto result = *this;
    for (size_t i = 0; i < count; ++i)
        if (overrides[i]) result.values[i] = *overrides[i];
    return result;
}

traffic::Limits Limits::encounters() const {
    return {values[close] * 1852, values[cpa] * 1852, values[tcpa] * 60};
}

std::optional<Limits> Limits::load(const fs::path& path) try {
    Limits limits;
    if (path.empty() || !fs::exists(path)) return limits;
    if (fs::file_size(path) > 4096) return {};
    const auto json = nlohmann::json::parse(std::ifstream(path));
    if (json.at("version") != 1) return {};
    for (size_t i = 0; i < count; ++i) {
        const auto& value = json.at(fields[i].key);
        if (i == depth && value == "off") continue;
        if (!value.is_number() || !valid(i, value.get<double>())) return {};
        limits.values[i] = value.get<double>();
    }
    return limits;
} catch (const std::exception&) {
    return {};
}

bool Limits::save(const fs::path& path) const try {
    if (path.empty()) return false;
    nlohmann::json json{{"version", 1}};
    for (size_t i = 0; i < count; ++i) {
        if (i == depth && values[i] == 0) json[fields[i].key] = "off";
        else if (valid(i, values[i])) json[fields[i].key] = values[i];
        else return false;
    }
#ifndef CHART_API_CHART_CAMERA_ONLY
    ::chart::saveDurableFile(path, json.dump(2));
#else
    auto tmp = path;
    tmp += ".tmp";
    std::ofstream out(tmp);
    out << json.dump(2);
    out.close();
    if (!out) return false;
    fs::rename(tmp, path);
#endif
    return true;
} catch (const std::exception&) {
    return false;
}
}
