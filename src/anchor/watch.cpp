/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "watch.hpp"
#include <chart_api/chart/coordinates.hpp>
#include <chart_api/chart/durable_file.hpp>
#include <nlohmann/json.hpp>
#include <cmath>
#include <fstream>
#include <numbers>
#include <stdexcept>

namespace helm::anchor {
using namespace std::chrono_literals;
namespace {
bool valid(GeoPoint point) {
    return std::abs(point.latitude) <= 90 && std::abs(point.longitude) <= 180;
}
bool reliable(const Fix& fix) {
    return valid(fix.point) && (!fix.accuracy || (*fix.accuracy >= 0 && std::isfinite(*fix.accuracy)));
}
bool usable(const Guard& g) {
    return valid(g.center) && g.radius >= 5 && g.radius <= 500 && !g.reference.empty() && g.reference.size() <= 1024;
}
}
std::optional<Fix> reference(Fix fix, std::optional<double> forward, std::optional<double> starboard,
                             std::optional<double> trueHeading) {
    if (!reliable(fix) || fix.reference.empty()) return {};
    // Without calibrated offsets bind the watch to this physical receiver.
    if (!forward || !starboard) return fix;
    const double distance = std::hypot(*forward, *starboard);
    if (!std::isfinite(distance)) return {};
    if (distance > 0) {
        if (!trueHeading || !std::isfinite(*trueHeading)) return {};
        fix.point = ::chart::geodesicDirect(fix.point, *trueHeading +
            std::atan2(-*starboard, -*forward) * 180 / std::numbers::pi, distance);
    }
    fix.reference = "midships";
    return fix;
}

void Watch::restore(std::filesystem::path path) {
    file = std::move(path);
    try {
        if (!std::filesystem::exists(file)) return;
        if (std::filesystem::file_size(file) > 8192) throw std::runtime_error("oversize watch");
        const auto j = nlohmann::json::parse(std::ifstream(file));
        if (j.at("version") != 1) throw std::runtime_error("unknown watch");
        if (!j.at("armed").get<bool>()) return;
        if (!j.at("radius").is_number_integer() || j.at("radius") < 5 || j.at("radius") > 500)
            throw std::runtime_error("invalid radius");
        Guard g{{j.at("lon"), j.at("lat")}, j.at("radius"), j.at("reference")};
        if (!usable(g)) throw std::runtime_error("invalid watch");
        active = g;
        interrupted = true;
        state = Status::gap;
    } catch (const std::exception&) {
        error = true;
    }
}

bool Watch::save(std::optional<Guard> g) {
    if (g && !usable(*g)) return false;
    if (file.empty()) {
        error = true;
        return false;
    }
    try {
        nlohmann::json j{{"version", 1}, {"armed", bool(g)}};
        if (g) {
            j["lon"] = g->center.longitude;
            j["lat"] = g->center.latitude;
            j["radius"] = g->radius;
            j["reference"] = g->reference;
        }
        ::chart::saveDurableFile(file, j.dump());
        active = std::move(g);
        error = false;
        since.reset();
        return true;
    } catch (const std::exception&) {
        error = true;
        return false;
    }
}
bool Watch::arm(const std::optional<Fix>& fix, int radius, std::optional<GeoPoint> selected) {
    if (active || !fix || !reliable(*fix) || fix->degraded || (fix->accuracy && *fix->accuracy >= radius)) return false;
    if (!save(Guard{selected.value_or(fix->point), radius, fix->reference})) return false;
    state = Status::gap;
    return true;
}
bool Watch::resize(int radius) {
    return active && save(Guard{active->center, radius, active->reference});
}
bool Watch::disarm() {
    if (!active || !save({})) return false;
    state = Status::off;
    outside = interrupted = false;
    last.reset();
    distance.reset();
    bearing.reset();
    accuracy.reset();
    return true;
}
void Watch::sample(const std::optional<Fix>& fix, Clock::time_point now) {
    if (!active) return;
    if (last && now - *last > 5s) {
        since.reset();
        interrupted = true;
    }
    last = now;
    distance.reset();
    bearing.reset();
    accuracy.reset();
    if (!fix || !reliable(*fix) || fix->reference != active->reference) {
        since.reset();
        state = !fix ? Status::noFix : !reliable(*fix) ? Status::degraded : Status::referenceLost;
        return;
    }
    auto line = ::chart::geodesicInverse(active->center, fix->point);
    distance = line.distanceMetres;
    if (*distance > 0) bearing = line.initialBearingDegrees;
    accuracy = fix->accuracy;
    const double margin = accuracy.value_or(0);
    if (fix->degraded || margin >= active->radius || std::abs(*distance - active->radius) <= margin) {
        since.reset();
        state = Status::degraded;
        return;
    }
    if (*distance > active->radius + margin) {
        if (!since) since = now;
        if (now - *since >= 5s) outside = true;
    } else {
        since.reset();
        if (*distance < active->radius - margin - 1.) outside = false;
    }
    state = outside ? Status::outside : since ? Status::pending : Status::inside;
}
const char* Watch::label() const {
    switch (state) {
    case Status::gap: return "Waiting for fresh fix";
    case Status::noFix: return "Fix unavailable";
    case Status::referenceLost: return "Receiver reference changed";
    case Status::degraded: return "Accuracy uncertain";
    case Status::inside: return "Inside";
    case Status::pending: return "Outside · checking";
    case Status::outside: return "Outside guard circle";
    default: return "Disarmed";
    }
}
}
