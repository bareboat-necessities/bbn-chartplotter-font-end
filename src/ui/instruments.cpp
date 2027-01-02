/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "ui/drawing.hpp"
#include "ui/instruments/wind.hpp"

#include <uwd/ins_gauges.hpp>
#include <uwd/numeric_display.hpp>

#include <cmath>

namespace helm {
using namespace uwd;
namespace {
using vessel::Q;
using dashboard::Dial;

// Keep the source selector's pairing and expiry decisions. The steady-clock
// timestamp is an extra guard if a live producer stops publishing altogether.
// The result is in the unit that the interface shows.
Reading<double> sample(const State& state, Q q) {
    const auto* s = state.readings.get();
    auto value = s ? s->value(q) : std::nullopt;
    bool derived = false;
    switch (q) {
    case Q::SpeedOverGroundKn:
    case Q::CourseTrueDeg:
        // Standalone VTG can remain valid while the chart has no position fix.
        if (!s || !s->data[q].independent)
            value = q == Q::SpeedOverGroundKn ? state.speed() : state.course();
        break;
    case Q::DepthTransducerM: value = state.depth(); break;
    case Q::HeadingTrueDeg:
    case Q::MagneticVariationDeg:
        if (s) {
            const auto heading = s->heading();
            value = q == Q::HeadingTrueDeg ? heading.trueDegrees : heading.variationEast;
            derived = heading.derived;
        } else if (state.gps) {
            value = q == Q::HeadingTrueDeg ? state.gps->fix.headingTrue : state.gps->fix.magneticVariation;
        }
        break;
    case Q::HeadingMagneticDeg:
        if (!s && state.gps) value = state.gps->fix.headingMagnetic;
        break;
    case Q::ApparentWindDeg:
    case Q::TrueWindAngleDeg:
    case Q::RollDeg:
        if (value) value = normalize_relative(*value);
        break;
    case Q::RateOfTurnDegS:
        if (value) *value *= 60; // Mini supplies degrees per second.
        break;
    default: break;
    }
    if (value) *value = dashboard::scale(q).show(*value);
    auto reading = finite_reading(Reading<double>::measured(value));
    if (reading.value && derived) reading.quality = DataQuality::estimated;
    if (reading.value && s && s->mode == vessel::Mode::live) {
        auto age = [&](Q key) { return s->data[key].age_us(s->data.now_us); };
        auto us = derived ? std::max(age(Q::HeadingMagneticDeg), age(Q::Position)) : age(q);
        reading.timestamp = s->captured - std::chrono::microseconds(us);
    }
    return reading;
}

const char* depthTitle(const State& state) {
    int offset = state.readings ? state.readings->depthOffsetCm() : 0;
    return offset < 0 ? "BELOW KEEL" : offset > 0 ? "BELOW SURFACE" : "DEPTH";
}

Rect cell(Rect r, size_t index, size_t count, bool numeric, bool portrait) {
    size_t cols = 1;
    if (numeric && portrait) cols = count == 4 ? 2 : std::min(count, size_t{3});
    if (!numeric && (count > 2 || portrait)) cols = std::min(count, size_t{2});
    const size_t rows = (count + cols - 1) / cols;
    const size_t row = index / cols, inRow = std::min(cols, count - row * cols);
    const float width = r.width / inRow, height = r.height / rows;
    return {r.x + (index % cols) * width, r.y + row * height, width, height};
}
} // namespace

void Helm::updateInstruments() {
    for (auto& refresh : instrumentUpdates) refresh();
}

void Helm::addInstruments(std::span<const vessel::Q> slots) {
    const bool numeric = model.page == Page::data;
    const auto theme = std::make_shared<Theme>(ui.theme());
    theme->font_scale = slots.size() > 2 ? 1.28f : 1.15f;
    theme->face = theme->background;
    ui.add<Illustration>([](Painter& p, Rect b, const Theme& t) {
          p.box(b, 0, t.background);
      }).set_bounds(area.instruments);

    for (size_t i = 0; i < slots.size(); ++i) {
        const auto key = slots[i];
        const auto& item = dashboard::definition(key);
        const auto scale = dashboard::scale(key);
        const auto box = cell(area.instruments, i, slots.size(), numeric, area.portrait);
        // Bind once per layout. Incoming samples update only the visible widgets.
        auto bind = [&](Widget& widget, auto refresh) {
            if (!numeric) widget.set_theme(theme);
            widget.set_bounds(slots.size() == 1 ? box : box.inset(2));
            widget.on_tap = [this] { open(Panel::instruments); };
            if (model.gps && !model.replay) widget.set_stale_timeout(vessel::lifetime);
            instrumentUpdates.emplace_back([this, key, refresh] { refresh(sample(model, key)); });
        };
        if (numeric) {
            NumericDisplay& display = item.bearing
                ? ui.add<BearingDisplay>(item.label, scale.symbol)
                : ui.add<NumericDisplay>(item.label, scale.symbol, item.decimals);
            if (key == Q::SpeedOverGroundKn || key == Q::SpeedThroughWaterKn) display.set_accent(&Theme::blue);
            bind(display, [this, &display, key](auto reading) {
                if (key == Q::DepthTransducerM) display.set_title(depthTitle(model));
                display.set_reading(reading);
            });
            continue;
        }
        switch (item.dial) {
        case Dial::compass: {
            auto& compass = ui.add<CompassGauge>();
            bind(compass, [&compass, key](auto reading) {
                compass.set_heading_reading(reading, key == Q::HeadingTrueDeg
                    ? HeadingReference::true_north : HeadingReference::magnetic_north);
            });
            break;
        }
        case Dial::turn: {
            auto& turn = ui.add<RateOfTurnGauge>();
            bind(turn, [&turn](auto reading) { turn.set_rate_reading(reading); });
            break;
        }
        case Dial::heel: {
            auto& heel = ui.add<HeelGauge>();
            bind(heel, [&heel](auto reading) { heel.set_angle_reading(reading); });
            break;
        }
        case Dial::horizon: {
            auto& horizon = ui.add<ArtificialHorizonGauge>();
            bind(horizon, [this, &horizon](auto pitch) {
                horizon.set_attitude_readings({sample(model, Q::RollDeg), pitch, {}});
            });
            break;
        }
        case Dial::wind: {
            auto& wind = ui.add<WindDial>(scale.symbol);
            wind.set_title(item.label);
            auto style = wind.style();
            style.ring_width = .045f;
            style.accent = &Theme::amber;
            style.title_offset = -.27f;
            wind.set_style(style);
            bind(wind, [this, &wind, key](auto speed) {
                wind.set_wind(sample(model, key == Q::ApparentWindKn ? Q::ApparentWindDeg : Q::TrueWindAngleDeg), speed);
            });
            break;
        }
        case Dial::speed:
        case Dial::depth:
        case Dial::course: {
            auto& gauge = ui.add<CircularGauge>();
            gauge.set_title(item.label);
            gauge.set_unit(scale.symbol);
            const bool course = item.dial == Dial::course;
            auto style = gauge.style();
            style.start_bearing = course ? 0 : -130;
            style.end_bearing = course ? 360 : 130;
            style.major_ticks = course ? 9 : 7;
            style.ring_width = .022f;
            style.value_arc_width = course ? 0 : .06f;
            style.title_offset = course ? -.26f : .8f;
            style.value_offset = .26f;
            style.value_width = .84f;
            style.unit_offset = .46f;
            style.decimals = item.decimals;
            style.accent = item.dial == Dial::depth ? &Theme::green : &Theme::blue;
            style.show_unclamped_readout = true;
            gauge.set_style(style);
            if (course) {
                gauge.set_range(0, 360);
                gauge.set_major_labels({"N", "NE", "E", "SE", "S", "SW", "W", "NW"});
            }
            bind(gauge, [this, &gauge, key, course, step = scale.tick](auto reading) {
                if (course) {
                    if (reading.value) reading.value = normalize_bearing(std::round(*reading.value));
                } else {
                    if (key == Q::DepthTransducerM) gauge.set_title(depthTitle(model));
                    const auto value = reading.value.value_or(0.);
                    const double span = std::max(step * 6, std::ceil(std::abs(value) / 6) * 6);
                    gauge.set_range(value < 0 ? -span : 0., span);
                }
                gauge.set_reading(reading);
            });
            break;
        }
        case Dial::none: break; // Excluded by the layout validator and picker.
        }
    }
    updateInstruments();
}
} // namespace helm
