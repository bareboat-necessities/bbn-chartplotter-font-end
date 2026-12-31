#include "app/helm.hpp"
#include <unordered_map>

namespace helm {
namespace {
constexpr chart::OverlayId trafficBase = 1ULL << 40;
}
void Helm::showTraffic(const vessel::TrafficUpdate& update) {
    if (!update.reset && update.changes.empty()) return;
    chart::OverlayBatch batch;
    if (update.reset) {
        for (const auto& [id, record] : targets)
            batch.remove.push_back(trafficBase + id);
        targets.clear();
    }
    // A stalled UI can receive multiple messages for the same MMSI in one read.
    std::unordered_map<int32_t, std::shared_ptr<const vessel::Target>> latest;
    for (const auto& change : update.changes)
        latest[change.mmsi] = change.target;
    for (auto& [id, record] : latest) {
        if (!record || !record->position) {
            if (targets.erase(id)) batch.remove.push_back(trafficBase + id);
            continue;
        }
        targets[id] = record;
        chart::DynamicOverlay item;
        item.id = trafficBase + id;
        const auto& p = *record->position;
        auto bearing = record->headingDeg ? record->headingDeg : record->courseDeg;
        item.geometry =
            chart::OverlaySymbol{{p.longitude, p.latitude},
                                 bearing.value_or(0),
                                 bearing ? chart::OverlayGlyph::arrow : chart::OverlayGlyph::diamond};
        item.style.stroke = record->stale ? 0xff888888 : 0xff66c342;
        item.style.lineWidthPixels = 2;
        batch.upsert.push_back(std::move(item));
    }
    if (!batch.upsert.empty() || !batch.remove.empty()) {
        auto applied = engine->overlays().apply(std::move(batch));
        if (!applied || !applied.value().rejected.empty())
            std::fputs("AIS overlay update rejected\n", stderr);
    }
    ui.invalidate();
}

void Helm::inspectTraffic(uwd::Point point) {
    if (targets.empty()) return;
    auto hits = engine->overlays().pick({point.x, point.y}, 14);
    if (!hits) return;
    for (auto hit : hits.value()) {
        if (hit.id < trafficBase || hit.id >= trafficBase + 1000000000) continue;
        selectedTarget = static_cast<int32_t>(hit.id - trafficBase);
        if (targets.contains(selectedTarget)) {
            open(Panel::traffic);
            return;
        }
    }
}
} // namespace helm
