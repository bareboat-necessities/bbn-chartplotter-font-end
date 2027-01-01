/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "display.hpp"
#include <cmath>
#include <numbers>
#include <map>

namespace helm::radar {
namespace {
std::optional<double> number(const Json& object, const char* key, bool signedValue = false) {
    auto value = object.find(key);
    if (value == object.end() || !value->is_number()) return {};
    auto n = value->get<double>();
    if (!std::isfinite(n) || (!signedValue && n < 0)) return {};
    return n;
}
std::optional<double> degrees(const Json& object, const char* key) {
    auto radians = number(object, key);
    if (!radians || *radians >= 2 * std::numbers::pi) return {};
    return *radians * 180 / std::numbers::pi;
}
}

// All provider JSON ends here. A relative distance and bearing alone do not
// create a geographic fix. COG and SOG must be explicitly ground-relative.
void Display::updateTracks() {
    std::map<traffic::Identity, traffic::Observation> previous;
    for (const auto& track : tracks) previous.emplace(track->id, track);
    tracks.clear();
    if (!data.online || sheet == Sheet::source) return;
    using traffic::Report;
    std::string scanner = selection.id;
    if (data.radars.contains(selection.id)) {
        const auto& d = data.radars.at(selection.id);
        if (d.contains("serialNumber") && d.at("serialNumber").is_string())
            scanner = d.at("serialNumber").get<std::string>().substr(0, 128);
    }
    for (auto& [trackId, item] : data.targets.items()) {
        auto r = std::make_shared<Report>();
        r->id = {0, selection.root, scanner, selection.id, trackId, data.source.generation};
        auto status = item.value("status", "");
        r->state = status == "lost" ? traffic::State::lost :
                   status == "tracking" ? traffic::State::tracking : traffic::State::acquiring;
        if (auto stamp = data.targetTimes.find(trackId); stamp != data.targetTimes.end()) {
            r->observedUs = stamp->second.observedUs;
            r->providerUtcMs = stamp->second.utcMs;
        }
        if (item.contains("position")) {
            auto& p = item.at("position");
            r->rangeM = number(p, "distance");
            r->bearingDeg = degrees(p, "bearing");
            if (origin && north && p.contains("longitude") && p.contains("latitude"))
                r->position = traffic::GeoPoint{p.at("longitude"), p.at("latitude")};
        }
        if (!r->position && r->state == traffic::State::tracking)
            r->state = traffic::State::unregistered;
        if (item.contains("danger")) {
            const auto& danger = item.at("danger");
            r->providerCpaM = number(danger, "cpa");
            r->providerTcpaS = number(danger, "tcpa", true);
        }
        if (auto speed = number(item, "speedOverGround")) r->speedKn = *speed * 3600 / 1852;
        r->courseDeg = degrees(item, "courseOverGroundTrue");
        r->speedUs = r->courseUs = r->observedUs;
        if (r->position && r->state == traffic::State::tracking) {
            if (auto old = previous.find(r->id); old != previous.end() &&
                old->second->state == traffic::State::tracking) r->trail = old->second->trail;
            if (r->trail.empty() || r->trail.back() != *r->position) {
                if (r->trail.size() >= 64) r->trail.erase(r->trail.begin());
                r->trail.push_back(*r->position);
            }
        }
        tracks.push_back(std::move(r));
    }
}
} // namespace helm::radar
