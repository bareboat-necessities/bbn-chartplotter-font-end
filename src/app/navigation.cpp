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
}

void Helm::connect(const vessel::Preferences& profile) {
    if (!liveSession) return;
    showTraffic({.reset = true});
    model.readings.reset();
    vesselData.start(profile.options(gpsEndpoint, gpsDevice), [] {
        SDL_Event event{};
        event.type = SDL_USEREVENT;
        SDL_PushEvent(&event);
    });
    readings = vesselData.subscribe();
    refreshGps();
}

void Helm::refreshGps() {
    if (auto update = readings.take()) {
        showTraffic(update->traffic);
        auto previous = std::exchange(model.readings, update->snapshot);
        const auto& next = *model.readings;
        bool changed = !previous || previous->status != next.status || previous->endpoint != next.endpoint;
        for (size_t i = 0; !changed && i < signalk_mini::quantity_count; ++i)
            changed = next.data.changed(static_cast<vessel::Q>(i), previous->data);
        if (changed) receive(gpsd::adapt(next, gpsd::Clock::now()));
        else if (model.panel == Panel::connections) ui.invalidate();
    }
    if (model.gps && model.gps->expire(gpsd::Clock::now())) receive(*model.gps);
}

void Helm::centerOnFix() {
    if (!engine->navigation().centerOnBoat() || !awaitingFirstFix) return;
    auto live = view();
    live.metersPerPixel = initialScale;
    engine->actions().restore(live, engine->actions().viewport());
    awaitingFirstFix = false;
}

void Helm::receive(gpsd::Report report) {
    report.expire(gpsd::Clock::now());
    if (!model.equipment.compass) {
        report.fix.headingTrue.reset();
        report.fix.headingMagnetic.reset();
    }
    auto &nav = engine->navigation();
    if (!model.gps) nav.setFreshness(gpsd::lifetime).value();
    if (report.status == gpsd::Status::valid && !nav.update(report.fix)) report = {gpsd::Status::noFix};
    if (report.status == gpsd::Status::valid) {
        if (follow && model.page != Page::radar) centerOnFix();
    } else {
        nav.clearFix().value();
    }
    model.gps = std::move(report);
    updateSpeed();
    updateWind();
    ui.invalidate();
}

void Helm::updateSpeed() {
    if (!speedGauge) return;
    auto speed = model.speed();
    speedGauge->set_range(0, std::max(12., std::ceil(speed.value_or(0.) / 6) * 6));
    if (speed)
        speedGauge->set_value(*speed);
    else
        speedGauge->clear_value();
}
} // namespace helm
