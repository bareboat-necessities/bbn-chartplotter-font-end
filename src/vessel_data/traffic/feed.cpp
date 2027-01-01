/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "feed.hpp"
#include <algorithm>
#include <string_view>

namespace helm::vessel {
using namespace ship_data_model;
namespace {
Kind category(const AisTargetData<double>& t) {
    switch (t.mmsi.value / 1000000) {
    case 970: return Kind::sart;
    case 972: return Kind::mob;
    case 974: return Kind::epirb;
    }
    if (t.sar_aircraft) return Kind::aircraft;
    if (t.base_station) return Kind::base;
    if (t.aid_to_navigation) {
        if (!t.virtual_aid.valid || t.remote(AisField::Special)) return Kind::aid;
        return t.virtual_aid.value ? Kind::virtualAid : Kind::physicalAid;
    }
    if (t.class_known) return t.class_b ? Kind::classB : Kind::classA;
    return Kind::unknown;
}

Details describe(const AisTargetData<double>& t) {
    Details d;
    d.kind = category(t);
    d.callSign = t.call_sign;
    d.destination = t.destination;
    d.safety = t.safety_text;
    d.safetyUs = t.safety_us;
    d.safetySource = t.safety_input_id;
    d.safetyDestination = t.safety_destination;
    d.seenUs = t.last_seen_us;
    d.nameSource = t.name_input_id;
    d.positionSource = t.position_input_id;
    d.remoteMask = t.remote_mask;
    if (d.remoteMask) d.remoteSources.assign(std::begin(t.remote_id), std::end(t.remote_id));
    if (t.imo_number.valid && t.imo_number.value) d.imo = t.imo_number.value;
    if (t.ship_type.valid && t.ship_type.value) d.shipType = t.ship_type.value;
    if (t.navigation_status.valid) d.status = t.navigation_status.value;
    if (t.aid_type.valid) d.aidType = t.aid_type.value;
    if (t.length_m.valid) d.lengthM = t.length_m.value;
    if (t.beam_m.valid) d.beamM = t.beam_m.value;
    if (t.rate_of_turn_deg_min.valid) d.turnDegMin = t.rate_of_turn_deg_min.value;
    if (t.latitude_deg.valid && t.longitude_deg.valid && !t.remote(AisField::Position)) {
        d.highAccuracy = t.position_accuracy;
        d.raim = t.raim;
    }
    d.speedUs = t.speed_over_ground_kn.last_update_us;
    d.courseUs = t.course_over_ground_deg.last_update_us;
    d.headingUs = t.true_heading_deg.last_update_us;
    d.statusUs = t.navigation_status.last_update_us;
    d.turnUs = t.rate_of_turn_deg_min.last_update_us;
    return d;
}
} // namespace

Activation Details::activation() const {
    if (kind != Kind::mob && kind != Kind::sart && kind != Kind::epirb) return {};
    Activation latest = evidence;
    if (latest.state == Beacon::none || statusUs > latest.timeUs) {
        if (status == 14) latest = {Beacon::active, statusUs};
        if (status == 15) latest = {Beacon::test, statusUs};
    }
    const std::string_view t = safety;
    // M.1371-6 §A8-6 permits exactly three supplemental ID characters
    // after the status. Do not accept arbitrary text containing a keyword.
    const auto matches = [t](std::string_view text) {
        if (t == text) return true;
        if (t.size() != text.size() + 4 || !t.starts_with(text) || t[text.size()] != ' ') return false;
        return std::ranges::all_of(t.substr(text.size() + 1), [](char c) {
            return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        });
    };
    if (!safetyDestination && safetyUs >= latest.timeUs) {
        if (matches("SART ACTIVE") || matches("MOB ACTIVE") || matches("EPIRB ACTIVE"))
            return {Beacon::active, safetyUs};
        if (matches("SART TEST") || matches("MOB TEST") || matches("EPIRB TEST"))
            return {Beacon::test, safetyUs};
        if (matches("SART OFF") || matches("MOB OFF") || matches("EPIRB OFF") ||
            matches("MOB CANCEL") || matches("EPIRB CANCEL")) return {Beacon::uncertain, safetyUs};
    }
    if (latest.state == Beacon::none) latest.state = Beacon::uncertain;
    return latest;
}

void TrafficFeed::attach(Table& table) {
    targets = &table;
    table.context = this;
    table.observer = [](void* context, AisEvent event, int32_t mmsi, uint64_t) {
        auto& feed = *static_cast<TrafficFeed*>(context);
        feed.dirty[mmsi] = event;
        if (event == AisEvent::Expired || event == AisEvent::Evicted) {
            feed.activations.erase(mmsi);
            return;
        }
        // Several reports can be coalesced into a single immutable snapshot.
        // Capture explicit evidence before another safety message replaces it.
        int prefix = mmsi / 1000000;
        if (prefix != 970 && prefix != 972 && prefix != 974) return;
        auto slot = feed.targets->find(mmsi);
        if (slot < 0) return;
        auto details = describe(feed.targets->targets[slot]);
        auto& last = feed.activations[mmsi];
        details.evidence = last;
        last = details.activation();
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
            next->details = describe(t);
            if (auto e = feed.activations.find(id); e != feed.activations.end())
                next->details.evidence = e->second;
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
                if (old != live.end() && old->second->remote == next->remote &&
                    old->second->details.positionSource == next->details.positionSource && !old->second->stale)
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
