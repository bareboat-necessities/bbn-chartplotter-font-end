/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "app/helm.hpp"
#ifndef CHART_API_CHART_CAMERA_ONLY
#include <chart_api/chart/adapters/session.hpp>
#include "chart/tools.hpp"
#endif
#include <cmath>
#include <utility>

namespace helm {
void Helm::startGps(std::string endpoint, std::string device) {
    receive({});
#ifndef CHART_API_CHART_CAMERA_ONLY
    // Until a fix arrives, show the viewer's cached session, latest pack or
    // world overview instead of centering a live chart on the demo boat.
    const auto options = engine->options().snapshot();
    if (options.charts.localInputs.empty()) {
        const auto startup = chart::sdl::plan(options).settings;
        auto& camera = engine->actions();
        if (startup.savedHome) {
            camera.restore(*startup.savedHome, camera.viewport());
        } else {
            camera.fit(startup.home, camera.viewport());
        }
        awaitingFirstFix = true;
    }
    if (tools) {
        if (!liveSession && !preference.empty()) {
            auto file = preference;
            file += ".anchor.json";
            watch.restore(file);
            if (watch.guard()) {
                model.radius = watch.guard()->radius;
                drawGuard();
                rebuild();
            }
        }
        tools->restore();
        if (tools->mob.active()) {
            model.mobActive = true;
            show(Page::chart);
            follow = false;
            rebuild();
        }
    }
#endif
    gpsEndpoint = std::move(endpoint);
    gpsDevice = std::move(device);
    liveSession = true;
    connect(sensors);
    // A direct --page launch built the demo panel before the live session began.
    if (!instrumentUpdates.empty()) rebuild();
}

void Helm::wakeForData() {
    SDL_Event event{};
    event.type = SDL_USEREVENT;
    SDL_PushEvent(&event);
}

void Helm::connect(const vessel::Preferences& profile) {
    if (!liveSession) return;
    showTraffic({.reset = true});
    model.readings.reset();
    receive({});
    receiverEvents = {};
    auto options = profile.options(gpsEndpoint, gpsDevice);
    options.record = recording;
    if (!recording.empty() && ++recordingPart > 1) options.record += "." + std::to_string(recordingPart);
    vesselData.start(std::move(options), wakeForData);
    readings = vesselData.subscribe();
    refreshGps();
}

void Helm::refreshGps() {
    if (auto update = readings.take()) {
        receiverEvents.append(*update);
        if (model.replay && update->discontinuity) {
            trafficLayer.contacts.resetReplay(alarmService);
            overlap.clear();
            engine->navigation().clearFix().value();
            model.readings.reset();
#ifndef CHART_API_CHART_CAMERA_ONLY
            // A last-known fix for MOB is only meaningful within one replay interval.
            if (tools) {
                tools->vessel = {};
                tools->mob.tick(tools->vessel, gpsd::Clock::now());
            }
#endif
        }
        showTraffic(update->traffic);
        auto previous = std::exchange(model.readings, update->snapshot);
        const auto& next = *model.readings;
        bool changed = !previous || previous->status != next.status || previous->endpoint != next.endpoint ||
                       previous->device != next.device || previous->positionFeed != next.positionFeed;
        for (size_t i = 0; !changed && i < signalk_mini::quantity_count; ++i)
            changed = next.data.changed(static_cast<vessel::Q>(i), previous->data);
        if (changed) receive(gpsd::adapt(next, gpsd::Clock::now()));
        else if (model.panel == Panel::connections) ui.invalidate();
    }
    if (!model.replay && model.gps && model.gps->expire(gpsd::Clock::now())) receive(*model.gps);
}

void Helm::centerOnFix() {
    if (!engine->navigation().centerOnBoat() || !awaitingFirstFix) return;
    auto live = view();
    live.metersPerPixel = initialScale;
    engine->actions().restore(live, engine->actions().viewport());
    awaitingFirstFix = false;
}

void Helm::applyAntenna(const vessel::GnssReceiver& receiver) {
    const auto offsets = sensors.antenna(receiver);
    if (offsets == activeAntenna) return;
    auto hull = vesselGeometry();
    hull.antennaForwardMeters = offsets.forward;
    hull.antennaStarboardMeters = offsets.starboard;
    hull.antennaElevationMeters = offsets.elevation;
    engine->navigation().setVessel(hull).value();
    activeAntenna = offsets;
}

void Helm::receive(gpsd::Report report) {
    if (!model.replay) report.expire(gpsd::Clock::now());
    if (!model.equipment.compass) {
        report.fix.headingTrue.reset();
        report.fix.headingMagnetic.reset();
    }
    auto &nav = engine->navigation();
    if (!model.gps) nav.setFreshness(model.replay ? std::chrono::hours(24) : gpsd::lifetime).value();
    if (report.status == gpsd::Status::valid) {
        applyAntenna(report.receiver);
        auto fix = report.fix;
        // The engine ages a UTC fix against the host clock. Preserve voyage
        // UTC in the report and supply only playback age to this live feed.
        if (model.replay) fix.timestamp = {};
        if (!nav.update(fix)) report = {gpsd::Status::noFix};
    }
    if (report.status == gpsd::Status::valid) {
        if (!model.replay) lastFix = report.expires - gpsd::lifetime;
        if (follow && model.page != Page::radar) centerOnFix();
    } else {
        applyAntenna({});
        nav.clearFix().value();
    }
    if (model.readings && model.readings->mode == vessel::Mode::demo) model.readings.reset();
    model.gps = std::move(report);
    updateInstruments();
    ui.invalidate();
}

} // namespace helm
