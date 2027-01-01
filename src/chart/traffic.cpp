/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "app/helm.hpp"

namespace helm {
std::optional<chart::OverlayId> TrafficLayer::symbol(int32_t mmsi) const {
    auto it = symbols.find(mmsi);
    if (it == symbols.end()) return {};
    return it->second;
}

std::optional<int32_t> TrafficLayer::mmsi(chart::OverlayId id) const {
    auto it = identities.find(id);
    if (it == identities.end()) return {};
    return it->second;
}

bool TrafficLayer::apply(Graphics& graphics, const vessel::TrafficUpdate& update) {
    if (update.reset) {
        if (group && !graphics.clear(*group)) return false;
        records.clear();
        symbols.clear();
        identities.clear();
    }
    // A stalled UI can receive multiple messages for the same MMSI in one read.
    std::unordered_map<int32_t, std::shared_ptr<const vessel::Target>> latest;
    for (const auto& change : update.changes)
        latest[change.mmsi] = change.target;
    chart::MovingTargets movement;
    for (const auto& [id, record] : latest) {
        const auto key = symbol(id);
        if (!record || !record->position) {
            if (key) {
                if (!graphics.remove(*key)) return false;
                identities.erase(*key);
                symbols.erase(id);
                records.erase(id);
            }
            continue;
        }
        if (!group) {
            auto created = graphics.createGroup("AIS");
            if (!created) return false;
            group = created.value();
        }
        const auto& p = *record->position;
        auto bearing = record->headingDeg ? record->headingDeg : record->courseDeg;
        const auto prior = records.find(id);
        if (prior != records.end() && prior->second->stale == record->stale &&
            (prior->second->headingDeg || prior->second->courseDeg) == bearing.has_value()) {
            movement.update(*key, {p.latitude, p.longitude}, bearing);
        } else {
            chart::DynamicOverlay item;
            item.geometry = chart::OverlaySymbol{{p.longitude, p.latitude}, bearing.value_or(0),
                bearing ? chart::OverlayGlyph::arrow : chart::OverlayGlyph::diamond};
            item.style.stroke = record->stale ? 0xff888888 : 0xff66c342;
            if (key) {
                if (!graphics.update(*key, std::move(item))) return false;
            } else {
                auto created = graphics.add(*group, std::move(item));
                if (!created) return false;
                symbols[id] = created.value();
                identities[created.value()] = id;
            }
        }
        records[id] = record;
    }
    return movement.changes.empty() || graphics.submit(std::move(movement));
}

void Helm::showTraffic(const vessel::TrafficUpdate& update) {
    if (!update.reset && update.changes.empty()) return;
    if (!traffic.apply(engine->overlays(), update))
        std::fputs("AIS overlay update rejected\n", stderr);
    ui.invalidate();
}

void Helm::inspectTraffic(uwd::Point point) {
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (choosingAnchor) return;
#endif
    if (traffic.records.empty()) return;
    auto hits = engine->overlays().pick({point.x, point.y}, 14);
    if (!hits) return;
    for (const auto& hit : hits.value()) {
        if (auto id = traffic.mmsi(hit.id)) {
            selectedTarget = *id;
            open(Panel::traffic);
            return;
        }
    }
}
}
