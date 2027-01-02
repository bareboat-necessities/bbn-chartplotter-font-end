#include "chart/tools.hpp"
#include "ui/drawing.hpp"
#include <chart_api/chart/coordinates.hpp>
#include <uwd/controls/button.hpp>
#include <format>

namespace helm {
using namespace uwd;
using Field = chart::WeatherField;

void Helm::openForecast() {
    if (!tools || model.page != Page::chart || chartBusy() || choosingAnchor) return;
    auto& f = tools->forecast;
    auto p = ::chart::toGeographic(view().center);
    f.request.center = {p.latitude, p.longitude};
    f.list(tools->cache / "forecasts");
    open(Panel::forecast);
}

void Helm::pollForecast() {
    auto& f = tools->forecast;
    auto& weather = engine->weather();
    if (f.download && f.download->ready()) {
        f.message = f.download->error();
        if (f.message.empty()) {
            auto file = f.download->file;
            f.list(file.parent_path());
            if (weather.open(file, f.request.field)) f.candidate = file;
            else f.message = "Unable to open forecast";
        }
        f.download.reset();
        f.changed = true;
    }
    if (!f.candidate.empty()) {
        const auto state = weather.state();
        if (!state.loading) {
            if (state.inventory && state.inventory->path == f.candidate && state.diagnostic.empty()) {
                (void)engine->layers().show(chart::Layer::weather);
                f.message.clear();
            } else f.message = "Forecast unavailable";
            f.candidate.clear();
            f.changed = true;
        }
    }
    if (model.panel == Panel::forecast) {
        const auto state = weather.state();
        if (std::exchange(f.changed, false) || state.loading != f.loading || state.playing != f.playing)
            rebuild();
        ui.invalidate();
    }
}

void Helm::addForecast() {
    auto& f = tools->forecast;
    auto& weather = engine->weather();
    auto& q = f.request;
    const auto r = area.body;
    const float w = std::min(r.width - 10, 540.f), h = 376;
    const float x = middle(r).x - w/2, y = middle(r).y - h/2;
    ui.add<Illustration>([&f, &weather](Painter& p, Rect b, const Theme& t) {
        p.box(b, 12, t.panel, t.border, 1);
        const auto& c = f.request.center;
        auto line = [&](std::string text, float dy, Color color) {
            p.text(text, {middle(b).x, b.y + dy}, 15, color, Align::center, true, b.width - 12);
        };
        line(std::format("NOAA GRIB · {:.2f}° lat  {:.2f}° lon", c.latitude, c.longitude), 21, t.text);
        const auto state = weather.state();
        std::string status = f.message;
        if (f.download) status = std::format("{} KiB received", f.download->bytes()/1024);
        else if (state.loading) status = "Loading forecast…";
        else if (status.empty() && state.inventory)
            status = std::format("{} · {:%d %b %H:%M} UTC", chart::weatherScale(state.field).name,
                                 std::chrono::floor<std::chrono::minutes>(state.valid));
        line(status.empty() ? "No active forecast" : status, 220, t.amber);
    }).set_bounds({x, y, w, h});
    auto button = [&](std::string label, float dy, int i, int n, auto action, bool enabled = true) {
        auto& b = ui.add<Button>(label);
        b.set_bounds({x + i*w/n + 3, y + dy, w/n - 6, 48});
        b.set_enabled(enabled);
        b.on_tap = [&f, action] { action(); f.changed = true; };
    };
    auto state = weather.state();
    f.loading = state.loading;
    f.playing = state.playing;
    bool busy = f.download || state.loading;
    button(q.nam ? "NAM 12 km" : "GFS 0.25°", 41, 0, 3, [&q] { q.nam = !q.nam; }, !busy);
    button(std::format("{}° box", q.width), 41, 1, 3, [&q] { q.width = q.width == 20 ? 5 : 2*q.width; }, !busy);
    button(std::format("+{} h", q.hours), 41, 2, 3, [&q] { q.hours = q.hours == 48 ? 6 : q.hours + 6; }, !busy);
    button(q.field == Field::wind ? "Wind" : "Air temp", 94, 0, 2, [&q] {
        q.field = q.field == Field::wind ? Field::temperature : Field::wind;
    }, !busy);
    button(busy ? "Cancel" : "Download", 94, 1, 2, [this, &f, &weather] {
        if (f.download) f.download->cancel();
        else if (weather.state().loading) { weather.cancel(); f.candidate.clear(); f.message = "Cancelled"; }
        else f.download = std::make_unique<forecast::Download>(f.request, tools->cache / "forecasts");
    });
    bool files = !f.files.empty();
    button(files ? f.files[f.fileIndex].filename().string() : "No local files", 147, 0, 2, [&f] {
        f.fileIndex = (f.fileIndex + 1) % f.files.size();
    }, files && !busy);
    button("Open offline", 147, 1, 2, [&f, &weather] {
        if (weather.open(f.files[f.fileIndex])) f.candidate = f.files[f.fileIndex];
        else f.message = "Unable to open file";
    }, files && !busy);
    bool active = state.inventory && !busy;
    button("Previous", 246, 0, 3, [&weather] { weather.previous(); }, active);
    button(state.playing ? "Pause" : "Play", 246, 1, 3, [&weather] {
        if (weather.state().playing) weather.pause(); else weather.play();
    }, active && state.times.size() > 1);
    button("Next", 246, 2, 3, [&weather] { weather.next(); }, active);
    button("Fit", 311, 0, 3, [this, &weather] {
        follow = awaitingFirstFix = false;
        (void)engine->actions().fitBounds(weather.state().bounds);
        open(Panel::none);
    }, active);
    button("Overlay", 311, 1, 3, [this] { (void)engine->layers().toggle(chart::Layer::weather); }, active);
    button("Close", 311, 2, 3, [this] { open(Panel::none); });
}
}
