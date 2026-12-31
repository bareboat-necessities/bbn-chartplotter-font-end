#include "app/helm.hpp"
#ifndef CHART_API_CHART_CAMERA_ONLY
#include <chart_api/chart/adapters/session.hpp>
#endif
#include <cmath>

namespace helm {
void Helm::startGps(std::string endpoint) {
    receive({});
#ifndef CHART_API_CHART_CAMERA_ONLY
    // Until a fix arrives, show the viewer's cached session, latest pack or
    // world overview instead of centering a live chart on the demo boat.
    const auto options = engine->options().snapshot();
    if (options.charts.localInputs.empty()) {
        const auto startup = chart::sdl::plan(options).settings;
        auto& camera = engine->actions();
        if (startup.savedHome) {
            auto saved = *startup.savedHome;
            saved.rotation = saved.tilt = 0;
            camera.restore(saved, camera.viewport());
        } else {
            camera.fit(startup.home, camera.viewport());
        }
        awaitingFirstFix = true;
    }
#endif
    gpsClient = std::make_unique<gpsd::Client>(std::move(endpoint), [] {
        SDL_Event event{};
        event.type = SDL_USEREVENT;
        SDL_PushEvent(&event);
    });
}

void Helm::refreshGps() {
    if (gpsClient) {
        if (auto report = gpsClient->take()) receive(std::move(*report));
    }
    if (model.gps && model.gps->expire(gpsd::Clock::now())) receive(*model.gps);
}

void Helm::receive(gpsd::Report report) {
    report.expire(gpsd::Clock::now());
    auto &nav = engine->navigation();
    if (!model.gps) nav.setFreshness(gpsd::lifetime).value();
    if (report.status == gpsd::Status::valid && !nav.update(report.fix)) report = {gpsd::Status::noFix};
    if (report.status == gpsd::Status::valid) {
        if (follow && model.page != Page::radar) {
            (void)nav.centerOnBoat();
            if (awaitingFirstFix) {
                auto live = view();
                live.metersPerPixel = initialScale;
                engine->actions().restore(live, engine->actions().viewport());
            }
        }
        awaitingFirstFix = false;
    } else {
        nav.clearFix().value();
    }
    model.gps = std::move(report);
    updateSpeed();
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
