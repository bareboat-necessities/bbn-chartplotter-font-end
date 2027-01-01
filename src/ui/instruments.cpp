#include "ui/drawing.hpp"

#include <uwd/wind_instrument.hpp>

#include <cmath>

namespace helm {
using namespace uwd;

void Helm::addInstruments() {
    const Rect r = area.instruments;
    const bool below = area.portrait;
    const bool showWind = model.equipment.windSensor;
    if (model.page == Page::data) {
        ui.add<Illustration>([=, this](Painter& p, Rect b, const Theme& t) {
              p.box(b, 0, t.panel);
              auto correction = model.readings ? model.readings->depthOffsetCm() : 0;
              const char* labels[]{"SOG", "COG", correction < 0 ? "BELOW KEEL" : correction > 0 ? "SURFACE" : "DEPTH", "APP WIND"};
              constexpr const char* units[]{"kn", "°T", "m", "kn"};
              auto speed = model.speed(), course = model.course();
              const auto depth = model.depth(), wind = model.wind(vessel::Q::ApparentWindKn);
              const auto blank = Text().add("--");
              const Text values[]{speed ? number(*speed, 1) : blank,
                                  course ? Text().add_padded(int(std::lround(*course)) % 360, 3) : blank,
                                  depth ? number(*depth, 1) : blank,
                                  wind ? number(*wind, 1) : blank};
              const int count = showWind ? 4 : 3;
              const int columns = below ? (showWind ? 2 : 3) : 1;
              const float w = b.width / columns, h = b.height / (count / columns);
              for (int i = 0; i < count; ++i) {
                  const float x = b.x + i % columns * w, y = b.y + i / columns * h;
                  if (i >= columns) p.line({x + 12, y}, {x + w - 12, y}, 1, t.border);
                  const float size = std::min({h * .39f, w * .25f, 44.f});
                  const float left = x + w * .105f;
                  p.text(labels[i], {left, y + h * .26f}, std::min(15 * area.scale, h * .2f), t.muted,
                         Align::left);
                  p.text(values[i], {left, y + h * .64f}, size, i == 0 ? t.blue : t.text, Align::left);
                  p.text(units[i], {left + p.measure(values[i], size) + 8, y + h * .7f}, 14 * area.scale,
                         t.muted, Align::left);
              }
          }).set_bounds(r);
        return;
    }
    const float w = below && showWind ? r.width / 2 : r.width;
    const float h = !below && showWind ? r.height / 2 : r.height;
    ui.add<Illustration>([=](Painter& p, Rect b, const Theme& t) {
          p.box(b, 0, t.panel);
          if (!showWind) return;
          if (below)
              p.line({b.x + w, b.y + 12}, {b.x + w, b.bottom() - 12}, 1, t.border);
          else
              p.line({b.x + 14, b.y + h}, {b.right() - 14, b.y + h}, 1, t.border);
      }).set_bounds(r);
    auto& speed = ui.add<CircularGauge>();
    speedGauge = &speed;
    updateSpeed();
    speed.set_title("SOG");
    speed.set_unit("KNOTS");
    auto dial = std::make_shared<Theme>(ui.theme());
    dial->font_scale = 1.15f;
    dial->face = dial->background;
    auto configure = [&](CircularGauge& gauge) {
        const bool sog = &gauge == &speed;
        gauge.set_theme(dial);
        gauge.set_card_visible(false);
        auto style = gauge.style();
        style.start_bearing = sog ? -130 : -150;
        style.end_bearing = -style.start_bearing;
        style.major_ticks = sog ? 7 : 11;
        style.ring_width = .022f;
        style.value_arc_width = sog ? .06f : 0;
        style.label_radius = .66f;
        style.title_offset = .8f;
        style.value_offset = sog ? .26f : .29f;
        style.value_width = sog ? .8f : .88f;
        style.unit_offset = .46f;
        style.decimals = 1;
        style.accent = sog ? &Theme::blue : &Theme::amber;
        gauge.set_style(style);
        gauge.set_bounds({r.x + (!sog && below ? w : 0), r.y + (!sog && !below ? h : 0), w, h});
    };
    configure(speed);
    if (!showWind) return;
    auto& wind = ui.add<WindAngleGauge>();
    wind.set_title("APP WIND");
    wind.set_unit("");
    windGauge = &wind;
    updateWind();
    wind.set_range(-150, 150);
    wind.set_zones({{-150, -20, &Theme::port}, {20, 150, &Theme::starboard}});
    configure(wind);
}

void Helm::updateWind() {
    if (!windGauge) return;
    auto speed = model.wind(vessel::Q::ApparentWindKn);
    auto angle = model.wind(vessel::Q::ApparentWindDeg);
    if (angle) windGauge->set_angle_deg(*angle);
    else windGauge->set_angle_reading({});
    if (speed) windGauge->set_speed_kn(*speed);
    else windGauge->set_speed_reading({});
}
} // namespace helm
