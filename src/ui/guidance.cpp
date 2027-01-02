/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "chart/tools.hpp"
#include "ui/drawing.hpp"
#include "ui/route/guidance.hpp"
#include <uwd/circular_gauge.hpp>
#include <uwd/controls/button.hpp>
#include <uwd/numeric_display.hpp>
#include <format>

namespace helm {
using namespace uwd;
using namespace std::chrono;
using ::chart::app::routeClock;
using ::chart::app::routeStatus;
using ::chart::app::sameLeg;
using ::chart::app::trackSide;

void Helm::refreshGuidance() {
    auto& t = *tools;
    auto next = engine->navigation().snapshot().route;
    const bool changed = t.route && next && !sameLeg(*t.route, *next);
    const bool paused = t.route && next && t.route->suspended != next->suspended;
    const bool newSample = !t.route || !next || t.route->sequence != next->sequence ||
                           t.route->calculated != next->calculated;
    t.route = std::move(next);
    const bool panel = model.panel == Panel::guidance || model.panel == Panel::nextLeg || model.panel == Panel::stopRoute;
    const bool editing = model.page == Page::chart && (t.ruler.open() || t.packs.open() ||
                         (t.planner.open() && !t.planner.onConsole()));
    const bool button = t.route && !t.mob.active() && !editing;
    const bool toggle = std::exchange(t.guidanceButton, button) != button;
    if (panel && (!button || changed || paused)) {
        // A captured confirmation belongs to one activation and one leg.
        open(button ? Panel::guidance : Panel::none);
        rebuild();
    } else if (toggle && model.panel == Panel::none && model.page != Page::radar && model.page != Page::home) {
        rebuild();
    } else if (panel && newSample) {
        if (t.updateGuidance) t.updateGuidance();
        ui.invalidate();
    }
}

std::optional<Rect> Helm::guidanceBounds() const {
    if (!tools || model.page == Page::radar || choosingAnchor || !tools->guidanceButton || !tools->route ||
        tools->mob.active()) return {};
    return Rect{area.chart.x + 9, area.chart.y + 9, 90, 48};
}

void Helm::addGuidanceButton() {
    const auto bounds = guidanceBounds();
    if (!bounds) return;
    ui.add<HelmButton>("Guidance", [](Painter& p, Rect b, const Theme& t) {
        p.box(b.inset(2), 9, t.panel, t.blue, 1);
        p.text("Guidance", middle(b), 15, t.blue, Align::center, true, b.width - 6);
    }, [this] { open(Panel::guidance); }).set_bounds(*bounds);
}

void Helm::addGuidance() {
    auto& t = *tools;
    const auto& s = *t.route;
    const bool narrow = area.body.width < 530;
    const float width = std::min(580.f, area.body.width - 12);
    const float height = narrow ? 364.f : 328.f;
    const float x = middle(area.body).x - width / 2, y = middle(area.body).y - height / 2;
    const float row = y + height - 57;
    const bool next = model.panel == Panel::nextLeg;
    const bool stop = model.panel == Panel::stopRoute;
    ui.add<Illustration>([=, this](Painter& p, Rect b, const Theme& theme) {
        const auto& leg = *tools->route;
        p.box(b, 12, theme.panel, theme.border, 1);
        const auto status = routeStatus(leg);
        const bool warning = !leg.completed && (!leg.distanceMeters || leg.missed || leg.offTrack ||
                            leg.validity != chart::RouteValidity::current);
        auto center = [&](std::string text, float offset, float size, Color color) {
            p.text(text, {middle(b).x, y + offset}, size, color, Align::center, true, width - 20);
        };
        center(std::format("{}/{}  ·  {}", leg.leg + 1, leg.legCount, leg.target), 21, 20, theme.text);
        center(status, 45, 16, warning ? theme.amber : theme.blue);

        // The console's signed XTE scale, with a short explicit side label.
        const float cy = y + 157, span = narrow ? 62 : 92;
        const Point origin{x + 13 + span, cy};
        for (int i = -4; i <= 4; ++i) {
            const float at = origin.x + span * i / 4;
            p.line({at, cy - (i ? 5.f : 11.f)}, {at, cy + (i ? 5.f : 11.f)}, 2, i ? theme.muted : theme.text);
        }
        std::string xte = "XTE —";
        if (leg.crossTrackMeters) {
            const float offset = float(std::clamp(*leg.crossTrackMeters / 25., -1., 1.));
            p.disc({origin.x + span * offset, cy}, 5, leg.offTrack ? theme.amber : theme.blue);
            xte = std::format("XTE {:+.0f} m  {}", *leg.crossTrackMeters, trackSide(leg.side));
        }
        p.text(xte, {b.right() - 13, cy}, 16, theme.text, Align::right, true, width - span * 2 - 36);
        auto time = [&](std::optional<chart::UtcTime> eta) {
            return eta ? routeClock(leg.calculated, *eta) : std::string("—");
        };
        auto minutesLeft = leg.waypointTtg ? std::format("{} min", ceil<minutes>(*leg.waypointTtg).count()) : "—";
        auto remaining = leg.remainingMeters ? ::chart::MeasureTool::distanceText(*leg.remainingMeters) : "—";
        center(std::format("TTG {}  ·  WPT ETA {} UTC", minutesLeft, time(leg.waypointEta)), 188, 16, theme.text);
        auto end = std::format("{} left  ·  ETA {} UTC", remaining, time(leg.destinationEta));
        if (narrow) {
            center(leg.destination, 215, 15, theme.muted);
            center(end, 237, 16, theme.blue);
        } else center(leg.destination + "  ·  " + end, 214, 16, theme.blue);
        std::string limits;
        if (leg.minimumUnderKeelClearanceMeters)
            limits = std::format("UKC {:.1f} m", *leg.minimumUnderKeelClearanceMeters);
        if (leg.minimumOverheadClearanceMeters)
            limits += std::format("   Overhead {:.1f} m", *leg.minimumOverheadClearanceMeters);
        center(limits.empty() ? "Clearances unavailable" : limits, narrow ? 262 : 237, 14, theme.amber);
        const auto note = next ? "Confirm advance at arrival?" : stop ? "Stop active guidance?" :
                          !tools->guidanceError.empty() ? tools->guidanceError :
                          !leg.operations.empty() ? leg.operations.front() : "";
        center(note, height - 74, 14, theme.amber);
    }).set_bounds({x, y, width, height});

    // A true-bearing dial supplements the numerical readout on wide screens.
    CircularGauge* dial = nullptr;
    if (!narrow) {
        dial = &ui.add<CircularGauge>();
        dial->set_range(0, 360);
        dial->set_major_labels({"N", "E", "S", "W"});
        auto style = dial->style();
        style.start_bearing = 0;
        style.end_bearing = 360;
        style.major_ticks = 5;
        style.ring_width = .022f;
        style.accent = &Theme::blue;
        dial->set_style(style);
        dial->set_bounds({x + 8, y + 62, 86, 75});
    }
    const float start = x + 8 + (narrow ? 0 : 88);
    const float w = (x + width - 8 - start) / 3;
    auto& bearing = ui.add<BearingDisplay>("BRG", "°T");
    auto& distance = ui.add<NumericDisplay>("Leg", distanceScale().symbol, 2);
    auto& vmg = ui.add<NumericDisplay>("VMG", speedScale().symbol, 1);
    bearing.set_bounds({start, y + 62, w - 2, 75});
    distance.set_bounds({start + 1 + w, y + 62, w - 2, 75});
    vmg.set_bounds({start + 2 + 2 * w, y + 62, w - 2, 75});
    t.updateGuidance = [&t, dial, &bearing, &distance, &vmg] {
        const auto& current = *t.route;
        if (dial) dial->set_reading(Reading<double>::measured(current.bearingTrue));
        bearing.set_value(current.bearingTrue);
        // The sheet is laid out again when its units change.
        const auto distanceNow = current.distanceMeters, speed = current.velocityMadeGoodKnots;
        distance.set_value(distanceNow ? std::optional{distanceScale().show(*distanceNow / 1852)} : std::nullopt);
        vmg.set_value(speed ? std::optional{speedScale().show(*speed)} : std::nullopt);
    };
    t.updateGuidance();

    auto button = [&](int i, int count, const char* title, auto action, bool enabled = true) {
        auto& control = ui.add<Button>(title);
        const auto stride = (width - 12) / count;
        control.set_bounds({x + 8 + stride * i, row, stride - 4, 48});
        control.set_enabled(enabled);
        control.on_tap = action;
    };
    auto apply = [this, reviewed = s](Panel operation) {
        auto current = engine->navigation().snapshot().route;
        open(Panel::guidance);
        if (!current || !sameLeg(reviewed, *current) || current->suspended != reviewed.suspended) {
            tools->guidanceError = "Leg changed · review again";
        } else if (operation == Panel::stopRoute) {
            engine->routing().stopGuidance();
            open(Panel::none);
        } else {
            auto& route = engine->routing();
            auto result = operation == Panel::nextLeg ? route.confirmNextLeg(reviewed.revision, reviewed.leg) :
                          reviewed.suspended ? route.resumeGuidance() : route.suspendGuidance();
            if (!result) tools->guidanceError = result.error().message;
        }
        tools->planner.refreshGuidance(*engine);
        ui.invalidate();
    };
    if (next || stop) {
        button(0, 2, "Cancel", [this] { open(Panel::guidance); });
        button(1, 2, next ? "Confirm next" : "Confirm stop", [apply, next] {
            apply(next ? Panel::nextLeg : Panel::stopRoute);
        });
    } else {
        button(0, 4, s.suspended ? "Resume" : "Pause", [apply] { apply(Panel::guidance); }, !s.completed);
        button(1, 4, "Next", [this] { open(Panel::nextLeg); }, !s.completed && !s.suspended);
        button(2, 4, "Stop", [this] { open(Panel::stopRoute); });
        button(3, 4, "Close", [this] { open(Panel::none); });
    }
}
} // namespace helm
