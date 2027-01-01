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

    std::set<Key> next;
    auto radarAlarms = [&](const radar::Display& d) {
        if (d.selection.root.empty() || d.selection.id.empty()) return;
        const auto source = d.selection.root + "/" + d.selection.id;
        const bool available = !hidden && model.page == Page::radar && model.panel != Panel::sleeping &&
                               d.sheet != radar::Sheet::source && d.data.online && !d.simulated() && !d.data.source.replay;
        if (!available) {
            Key key{Condition::monitoring, source};
            next.insert(key);
            alarmService.report({key, Severity::notice, d.selection.id + " · radar not monitored", Status::unavailable});
            return;
        }
        for (const auto& [name, value] : d.data.alarms.items()) {
            Key key{Condition::radar, source + "/" + name};
            next.insert(key);
            auto state = value.value("state", "");
            auto level = state == "emergency" ? Severity::emergency :
                         state == "alarm" ? Severity::danger : Severity::warning;
            alarmService.report({key, level, d.selection.id + " · " + value.value("message", name)});
        }
    };
    if (scope) {
        radarAlarms(*scope);
        if (scope->secondary) radarAlarms(*scope->secondary);
        else if (!scope->selection.root.empty() && !scope->splitChannel.empty() &&
                 scope->splitChannel != scope->selection.id) {
            Key key{Condition::monitoring, scope->selection.root + "/" + scope->splitChannel};
            next.insert(key);
            alarmService.report({key, Severity::notice, scope->splitChannel + " · radar not monitored",
                                 Status::unavailable});
        }
    }
    for (const auto& key : reportedRadar)
        if (!next.contains(key)) alarmService.resolve(key);
    reportedRadar = std::move(next);
    monitorTraffic();
    alarmService.tick();
    if (before != alarmService.revision()) ui.invalidate();
}
} // namespace helm
