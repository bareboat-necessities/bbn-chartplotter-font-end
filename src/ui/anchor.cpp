/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "ui/drawing.hpp"
#include <chart_api/chart/coordinates.hpp>
#include <uwd/controls/button.hpp>
#include <format>

namespace helm {
using namespace uwd;

std::optional<anchor::Fix> Helm::anchorFix() const {
    if (!liveSession || model.replay || !model.gps || model.gps->status != gpsd::Status::valid ||
        gpsd::Clock::now() >= model.gps->expires || !model.gps->receiver.connection) return {};
    const auto& report = *model.gps;
    const auto& nav = report.fix;
    if (!nav.position || nav.fix == chart::FixQuality::absent || nav.fix == chart::FixQuality::lost) return {};
    const auto& rx = report.receiver;
    anchor::Fix fix{{nav.position->longitude, nav.position->latitude}, nav.horizontalAccuracyMeters,
                    std::format("{}/{}", rx.connection, rx.identity), nav.fix == chart::FixQuality::degraded};
    return anchor::reference(fix, activeAntenna.forward, activeAntenna.starboard, nav.headingTrue);
}

void Helm::monitorAnchor(alarms::Clock::time_point now) {
    using namespace alarms;
    const auto previous = watch.status();
    if (watch.guard()) watch.sample(anchorFix(), now);
    if (previous != watch.status()) ui.invalidate();

    auto condition = [&](std::string id, bool active, Severity severity, std::string message,
                         Status state = Status::active) {
        Key key{Condition::anchor, std::move(id)};
        if (active) alarmService.report({key, severity, std::move(message), state});
        else alarmService.resolve(key);
    };
    const bool unavailable = watch.status() == anchor::Status::noFix ||
                             watch.status() == anchor::Status::referenceLost ||
                             watch.status() == anchor::Status::degraded;
    condition("guard", watch.breached(), Severity::danger,
              unavailable ? "Anchor outside · monitoring impaired" : "Anchor outside guard circle",
              unavailable ? Status::unavailable : Status::active);
    condition("fix", unavailable, Severity::warning, std::string("Anchor · ") + watch.label(), Status::unavailable);
    condition("restart", watch.gap(), Severity::warning, "Anchor · monitoring gap");
    condition("storage", watch.failed(), Severity::danger, "Anchor · storage error");
    condition("overlay", circleFailed, Severity::warning, "Anchor circle unavailable", Status::unavailable);
}

void Helm::drawGuard() {
    auto& overlays = engine->overlays();
    circleFailed = true;
    if (!anchorGroup && watch.guard()) {
        auto group = overlays.createGroup("Anchor watch");
        if (!group) return;
        anchorGroup = group.value();
    }
    if (anchorGroup && !overlays.clear(*anchorGroup)) return;
    if (const auto& guard = watch.guard()) {
        chart::DynamicOverlay item;
        item.policy.pickable = false;
        item.style.stroke = 0xff007ddd;
        item.style.lineWidthPixels = 3;
        item.geometry = chart::OverlayCircle{guard->center, double(guard->radius)};
        if (!overlays.add(*anchorGroup, item)) return;
        item.geometry = chart::OverlaySymbol{guard->center, 0, chart::OverlayGlyph::cross};
        item.style.sizePixels = 16;
        if (!overlays.add(*anchorGroup, item)) return;
    }
    circleFailed = false;
}

void Helm::locateGuard() {
    const auto& guard = *watch.guard();
    show(Page::chart);
    follow = awaitingFirstFix = false;
    auto camera = view();
    camera.center = ::chart::toProjected(guard.center);
    camera.rotation = camera.tilt = 0;
    const auto span = std::min(area.body.width, area.body.height);
    camera.metersPerPixel = guard.radius * 3.5 / span / ::chart::projectedToGroundScale(camera.center.y);
    engine->actions().restore(camera, engine->actions().viewport());
    engine->processEvents();
    ui.invalidate();
}

std::optional<Rect> Helm::anchorBounds() const {
    if (!tools || model.page != Page::chart || !(choosingAnchor || (watch.guard() && !chartBusy()))) return {};
    const auto r = area.chart;
    return Rect{std::max(114.f, middle(r).x - 80), r.bottom() - 55, 160, 48};
}

void Helm::addAnchorChart() {
    const auto bounds = anchorBounds();
    if (!bounds) return;
    const auto r = area.chart;
    if (choosingAnchor) {
        auto& cross = ui.add<Illustration>([](Painter& p, Rect b, const Theme& t) {
            const auto [x, y] = middle(b);
            p.ring({x, y}, 10, 3, t.background);
            p.ring({x, y}, 10, 1, t.amber);
            p.line({x - 18, y}, {x + 18, y}, 2, t.background);
            p.line({x, y - 18}, {x, y + 18}, 2, t.background);
        });
        cross.set_bounds(r);
        cross.set_touch_enabled(false);
    }
    ui.add<HelmButton>(choosingAnchor ? "Use crosshair" : "Inspect anchor", [this](Painter& p, Rect b, const Theme& t) {
        const auto [x, y] = middle(b);
        const auto tint = watch.breached() ? t.red : watch.status() == anchor::Status::inside ? t.blue : t.amber;
        p.box(b.inset(1), 8, t.panel, tint, 2);
        if (choosingAnchor) {
            p.text("Pan to anchor", {x, y - 8}, 13, t.text);
            p.text("Use crosshair", {x, y + 9}, 14, tint, Align::center, true);
        } else if (const auto& guard = watch.guard()) {
            auto distance = watch.distance ? std::format("{:.0f}", *watch.distance) : "—";
            p.text(std::format("Anchor  {} / {} m", distance, guard->radius), {x, y - 8}, 14, t.text, Align::center, true);
            p.text(watch.gap() ? "Monitoring gap" : watch.label(), {x, y + 9}, 13, tint, Align::center, true, b.width - 8);
        }
    }, [this] {
        if (choosingAnchor) {
            const auto r = area.chart;
            const chart::Point size{r.width, r.height};
            anchorSelection = ::chart::ChartCoordinates(view(), size, size).geoAtScreen({size.x / 2, size.y / 2});
        }
        open(Panel::anchor);
    }).set_bounds(*bounds);
}

void Helm::addAnchor() {
    const auto r = area.body;
    const auto width = std::min(414.f, r.width - 16);
    const auto x = middle(r).x - width / 2, y = middle(r).y - 170;
    const auto armed = bool(watch.guard());
    const bool confirm = model.panel == Panel::disarm;
    auto button = [&](std::string label, float left, float top, float w, auto action,
                      Button::Style style = Button::Style::plain) -> Button& {
        auto& control = ui.add<Button>(label, style);
        control.set_bounds({x + left, y + top, w, 48});
        control.on_tap = [this, action] { action(); ui.invalidate(); };
        return control;
    };
    ui.add<Illustration>([this, confirm](Painter& p, Rect b, const Theme& t) {
        auto text = [&](std::string message, float dy, Color color, float size = 15) {
            p.text(message, {middle(b).x, b.y + dy}, size, color, Align::center, true, b.width - 22);
        };
        const auto& guard = watch.guard();
        const auto fix = anchorFix();
        const auto tint = watch.breached() || confirm ? t.red : t.blue;
        p.box(b, 13, t.panel, tint, 1.5f);
        text(confirm ? "Disarm anchor watch?" : guard ? "Anchor watch  ·  Armed" : "Anchor watch  ·  Off", 25, tint, 21);
        auto center = guard ? std::optional{guard->center} : anchorSelection;
        if (!center && fix) center = fix->point;
        const auto label = guard ? "Fixed" : anchorSelection ? "Chart" : "GNSS";
        text(center ? std::format("{}  {:.6f}°  {:.6f}°", label, center->latitude, center->longitude)
                    : "Live GNSS position required", 58, t.text);
        auto accuracy = guard ? watch.accuracy : fix ? fix->accuracy : std::nullopt;
        auto reading = accuracy ? std::format("±{:.1f} m", *accuracy) : "Accuracy unknown";
        if (watch.distance) {
            auto bearing = watch.bearing ? std::format("{:03.0f}°T", *watch.bearing) : "—";
            reading = std::format("{:.1f} m  ·  {}  ·  {}", *watch.distance, bearing, reading);
        }
        text(reading, 85, t.text);
        text(guard ? std::format("{}  ·  {} m", watch.label(), guard->radius) :
             fix ? "Check center and radius before arming" : "Check receiver, heading and offsets",
             111, watch.status() == anchor::Status::inside ? t.blue : t.amber);
        if (watch.failed()) text("Storage error · check saved watch", 136, t.red);
        else if (watch.gap()) text("Monitoring gap · verify position", 136, t.amber);
        else if (circleFailed) text("Guard circle unavailable", 136, t.amber);
        else if (!guard && fix && fix->degraded) text("Degraded GNSS fix", 136, t.amber);
        else if (!guard && accuracy && *accuracy >= model.radius) text("Accuracy exceeds radius", 136, t.amber);
        else if (guard) text(guard->reference == "midships" ? "Midships reference" : "GNSS antenna reference", 136, t.muted);
        if (!confirm) text(std::format("Radius  {} m", model.radius), 180, t.text, 19);
        else text("Monitoring will stop", 216, t.red, 19);
    }).set_bounds({x, y, width, 340});

    const auto half = width / 2 - 16;
    if (confirm) {
        button("Disarm now", 12, 278, half, [this] {
            if (watch.disarm()) {
                drawGuard();
                open(Panel::none);
            }
        }, Button::Style::danger);
        button("Keep armed", 20 + half, 278, half, [this] { open(Panel::anchor); });
        return;
    }
    for (int sign : {-1, 1})
        button(sign < 0 ? "−5 m" : "+5 m", sign < 0 ? 12 : width - 90, 156, 78, [this, sign] {
            model.radius = std::clamp(model.radius + sign * 5, 5, 500);
        });
    if (armed) {
        button("Save radius", 12, 216, half, [this] {
            if (model.radius != watch.guard()->radius && watch.resize(model.radius)) drawGuard();
        });
        button("Show circle", half + 20, 216, half, [this] { locateGuard(); }).set_enabled(!chartBusy());
        button("Disarm…", half + 20, 278, half, [this] { open(Panel::disarm); }, Button::Style::danger);
    } else {
        button("Pick on chart", 12, 216, half, [this] {
            show(Page::chart);
            follow = false;
            choosingAnchor = true;
        }).set_enabled(!chartBusy());
        button(anchorSelection ? "Arm at chart point" : "Arm at GNSS", half + 20, 216, half, [this] {
            refreshGps();
            if (watch.arm(anchorFix(), model.radius, anchorSelection)) {
                drawGuard();
                if (chartBusy()) open(Panel::none);
                else locateGuard();
            }
        }, Button::Style::primary);
    }
    button(armed && watch.gap() ? "Review gap" : "Close", 12, 278, armed ? half : width - 24, [this] {
        if (watch.gap()) watch.reviewed();
        open(Panel::none);
    });
}
} // namespace helm
