/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "app/helm.hpp"
#include <set>
#ifndef CHART_API_CHART_CAMERA_ONLY
#include "chart/tools.hpp"
#endif

namespace helm {
using namespace alarms;

// Called by the input loop, including while hidden. Rendering and page
// construction never own thresholds, acknowledgement or the audio timer.
void Helm::monitor([[maybe_unused]] alarms::Clock::time_point now) {
    refreshGps();
    refreshRadar();
    const auto before = alarmService.revision();
    bool marked = model.mobActive || model.mark;
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (tools) {
        refreshMarkStorage();
        marked = tools->mob.active();
    }
#endif
    auto check = [&](Key key, bool active, Severity priority, std::string text, Status status = Status::active) {
        if (active) alarmService.report({key, priority, std::move(text), status});
        else alarmService.resolve(key);
    };
    check({Condition::mob, "helm"}, marked, Severity::emergency, "Man overboard");
    check({Condition::storage, "helm"}, model.mobWarning != MobWarning::none, Severity::danger,
          model.mobWarning == MobWarning::unsaved ? "MOB unsaved" : "Old MOB may return on restart");
    if (liveSession) {
        const bool disabled = model.gps && model.gps->status == gpsd::Status::disabled;
        alarmService.gnss(!disabled, model.position().has_value());
    }
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (liveSession && tools) monitorAnchor(now);
#endif
    depthAlarm.sample(alarmService, shallowMetres, model.depth(),
                      model.readings ? model.readings->depthOffsetCm() : 0);
    auto route = engine->navigation().snapshot().route;
    const bool tracking = route && !route->suspended && !route->completed;
    check({Condition::route, "navigation"}, tracking && (!model.position() || route->offTrack || route->missed),
          Severity::warning, !model.position() ? "Route · fix lost" : route && route->missed ? "Waypoint missed" : "Off track",
          model.position() ? Status::active : Status::unavailable);

    if (liveSession && scope) monitorScanners();
    monitorTraffic();
    alarmService.tick();
    if (before != alarmService.revision()) ui.invalidate();
}

void Helm::monitorScanners() {
    const auto& primary = scope->selection;
    std::set<std::string> configured;
    for (const auto& id : {primary.id, scope->splitChannel}) {
        if (primary.root.empty() || id.empty()) continue;
        auto source = primary.root + "/" + id;
        configured.insert(source);
        auto& scanner = scanners[source];
        if (!scanner.targets)
            scanner.targets = std::make_unique<radar::TargetStream>(radar::Selection{primary.root, id},
                                                                    model.equipment.compass);
        if (!scanner.stream)
            scanner.stream = std::make_unique<radar::AlarmStream>(radar::Selection{primary.root, id});
    }
    for (auto it = scanners.begin(); it != scanners.end();) {
        auto current = it++;
        auto& [source, scanner] = *current;
        const auto id = source.substr(source.rfind('/') + 1);
        const bool selected = configured.contains(source);
        auto update = scanner.stream ? scanner.stream->take() : radar::AlarmUpdates{};
        scanner.status = update.status;
        // Drain in order, even on disconnect. A clear and a recurrence can
        // both arrive between helm ticks. Never diff an incomplete snapshot.
        for (const auto& n : update.changes) {
            // Keep recent clears for ordering, but never evict an open alarm.
            auto& stamps = scanner.stamps;
            if (!stamps.contains(n.name) && stamps.size() >= 512) {
                auto oldest = stamps.end();
                for (auto i = stamps.begin(); i != stamps.end(); ++i)
                    if (!scanner.active.contains(i->first) &&
                        (oldest == stamps.end() || i->second < oldest->second)) oldest = i;
                if (oldest == stamps.end()) {
                    if (!n.clear()) scanner.overflow = true;
                    continue;
                }
                stamps.erase(oldest);
            }
            auto& last = stamps[n.name];
            if (n.stamp < last || (n.stamp == last && (n.clear() || !scanner.active.contains(n.name)))) continue;
            last = n.stamp;
            Key key{Condition::radar, source + "/" + n.name};
            if (n.clear()) {
                alarmService.resolve(key);
                scanner.active.erase(n.name);
            } else {
                scanner.active.insert(n.name);
                auto level = n.state == "emergency" ? Severity::emergency :
                             n.state == "alarm" ? Severity::danger : Severity::warning;
                alarmService.report({key, level, id + " · " + n.message});
            }
        }
        Key monitoring{Condition::monitoring, source};
        if (scanner.overflow)
            alarmService.report({monitoring, Severity::warning, id + " · radar monitoring unavailable · alarm limit",
                                 Status::unavailable});
        else if (selected && update.status == radar::Monitoring::live)
            alarmService.resolve(monitoring);
        else if (!scanner.active.empty() || (selected && update.status == radar::Monitoring::lost))
            alarmService.report({monitoring, Severity::notice, id + " · radar monitoring unavailable",
                                 Status::unavailable});
        else
            alarmService.resolve(monitoring);
        Key coverage{Condition::monitoring, source + "/targets"};
        if (!selected) {
            alarmService.resolve(coverage);
            if (scanner.targets) nextTraffic = {};
            scanner.targets.reset();
            scanner.stream.reset();
            if (scanner.active.empty() && !scanner.overflow) scanners.erase(current);
        } else if (auto now = radar::Clock::now(); now >= scanner.nextPoll) {
            scanner.nextPoll = now + std::chrono::milliseconds(500);
            nextTraffic = {};
            auto status = scanner.targets->poll();
            if (status == radar::Monitoring::lost)
                alarmService.report({coverage, Severity::notice, id + " · target monitoring unavailable",
                                     Status::unavailable});
            else
                alarmService.resolve(coverage);
        }
    }
}
} // namespace helm
