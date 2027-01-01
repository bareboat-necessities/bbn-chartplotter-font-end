/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "feed.hpp"
#include <algorithm>

namespace helm::vessel {
using namespace ship_data_model;
void TrafficFeed::attach(Table& table) {
    table.context = this;
    table.observer = [](void* context, AisEvent event, int32_t mmsi, uint64_t) {
        auto& feed = *static_cast<TrafficFeed*>(context);
        feed.dirty[mmsi] = event;
    };
}

void TrafficFeed::tick(signalk_mini::ModelStore<double>& store, uint64_t now) {
    auto& ais = store.model().ais;
    if (ais.own_vessel.mmsi.valid && own != ais.own_vessel.mmsi.value) {
        own = ais.own_vessel.mmsi.value;
        dirty[own] = AisEvent::Expired;
    }
    if (now >= lastSweep && now - lastSweep < 1000000) return;
    lastSweep = now;
    if (now > 180000000)
        ais_mark_targets_stale_older_than<double, AIS_TARGET_TABLE_CAPACITY>(ais.targets, now - 180000000,
                                                                             now);
    if (now > 600000000)
        ais_expire_targets_older_than<double, AIS_TARGET_TABLE_CAPACITY>(ais.targets, now - 600000000, now);
}

void TrafficLog::flush(TrafficFeed& feed, const TrafficFeed::Table& table) {
    for (auto [id, event] : feed.dirty) {
        const auto slot = table.find(id);
        std::shared_ptr<Target> next;
        if (slot >= 0 && id != feed.own && event != AisEvent::Expired && event != AisEvent::Evicted) {
            const auto& t = table.targets[slot];
            next = std::make_shared<Target>();
            next->mmsi = id;
            next->name = t.vessel_name;
            next->dynamicUs = std::max(t.last_dynamic_update_us, t.last_position_update_us);
            next->staticUs = t.last_static_update_us;
            next->remote = t.remote(AisField::Position);
            next->stale = t.stale;
            if (t.speed_over_ground_kn.valid) next->speedKn = t.speed_over_ground_kn.value;
            if (t.course_over_ground_deg.valid) next->courseDeg = t.course_over_ground_deg.value;
            if (t.true_heading_deg.valid) next->headingDeg = t.true_heading_deg.value;
            if (t.latitude_deg.valid && t.longitude_deg.valid) {
                next->position =
                    TrackPoint{t.latitude_deg.value, t.longitude_deg.value, t.last_position_update_us};
                auto old = live.find(id);
                if (old != live.end() && old->second->remote == next->remote && !old->second->stale)
                    next->trail = old->second->trail;
                if (next->trail.empty() || next->position->timeUs > next->trail.back().timeUs) {
                    if (next->trail.size() >= 64) next->trail.erase(next->trail.begin());
                    next->trail.push_back(*next->position);
                }
            }
        } else if (!live.contains(id))
            continue;
        apply({id, std::move(next)});
    }
    feed.dirty.clear();
}

void TrafficLog::apply(const TargetChange& change) {
    if (change.target)
        live[change.mmsi] = change.target;
    else
        live.erase(change.mmsi);
    if (log.size() == AIS_TARGET_TABLE_CAPACITY) log.pop_front();
    log.push_back(change);
    ++sequence;
}

TrafficUpdate TrafficLog::since(uint64_t& cursor, bool reset) const {
    TrafficUpdate result;
    if (reset || sequence - cursor > log.size()) {
        result.reset = true;
        for (auto& [id, target] : live)
            result.changes.push_back({id, target});
    } else {
        result.changes.assign(log.end() - static_cast<std::ptrdiff_t>(sequence - cursor), log.end());
    }
    cursor = sequence;
    return result;
}
} // namespace helm::vessel
