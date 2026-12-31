#include "ui/drawing.hpp"

#include <uwd/wind_instrument.hpp>

#include <array>
#include <cmath>

namespace helm {
using namespace uwd;
namespace {
struct ChartColors {
    Color water, shallow, shoal, land, coast, contour, label, track, vessel;
};

constexpr ChartColors colors[]{{rgb(0xd8eef5), rgb(0x86cfde), rgb(0x5cb7cf), rgb(0xefe6c9), rgb(0x897a59),
                                rgb(0x69a1b5), rgb(0x436979), rgb(0x973f8d), rgb(0x1063ac)},
                               {rgb(0x607b92), rgb(0x486e85), rgb(0x365e79), rgb(0x978574), rgb(0xc5ad95),
                                rgb(0x9bb2c1), rgb(0xe1e6ed), rgb(0xffb8e4), rgb(0x294f7d)},
                               {rgb(0x142b3c), rgb(0x1a4255), rgb(0x205266), rgb(0x493d39), rgb(0x826459),
                                rgb(0x356075), rgb(0x93b4bf), rgb(0xde8198), rgb(0x24778c)}};

class Bay final : public Illustration {
  public:
    Bay(Artwork draw, std::function<void(Point)> drag, std::function<void(double, Point)> zoom)
        : Illustration(std::move(draw)), drag(std::move(drag)), zoom(std::move(zoom)) {}

  private:
    std::function<void(Point)> drag;
    std::function<void(double, Point)> zoom;
    bool on_gesture(const Gesture& event) override {
        using Kind = Gesture::Kind;
        switch (event.kind) {
        case Kind::drag_begin:
        case Kind::drag: drag(event.delta); return true;
        case Kind::pinch: zoom(event.scale, event.position); return true;
        case Kind::wheel: zoom(std::exp2(event.delta.y * .5), event.position); return true;
        default: return false;
        }
    }
};

// Two imaginary shores in local coordinates relative to the simulated boat.
// Fill horizontal strips so adjacent sections have no antialiasing seams.
void shore(Painter& p, Rect r, Point boat, float scale, float sign, const ChartColors& c) {
    constexpr Point profile[]{{-215, -500}, {-177, -240}, {-158, -172}, {-194, -141},
                              {-201, -94},  {-251, -76},  {-286, -22},  {-346, -12},
                              {-365, 22},   {-450, 57},   {-700, 255}};
    auto project = [&](Point q) { return Point{boat.x + sign * scale * q.x, boat.y + sign * scale * q.y}; };
    for (size_t i = 1; i < std::size(profile); ++i) {
        auto a = project(profile[i - 1]), b = project(profile[i]);
        if (sign < 0) std::swap(a, b);
        const float start = std::max(r.y, std::round(a.y));
        const float end = std::min(r.bottom(), std::round(b.y));
        for (float y = start; y < end; ++y) {
            const float x = std::lerp(a.x, b.x, (y + .5f - a.y) / (b.y - a.y));
            const float edge = sign > 0 ? r.x : r.right();
            auto band = [&](float from, float to, Color fill) {
                if ((to - from) * sign > 0) p.box({std::min(from, to), y, std::abs(to - from), 1}, 0, fill);
            };
            band(edge, x, c.land);
            band(x, x + sign * 41 * scale, c.shoal);
            band(x + sign * 41 * scale, x + sign * 78 * scale, c.shallow);
        }
        p.line(a, b, 1.6f, c.coast);
    }
    for (float offset : {0.f, 42.f}) {
        auto contour = [&](float y) {
            return project({-260 - y * .76f + 20 * std::sin(y * .032f) + offset, y});
        };
        for (int y = -415; y < 340; y += 6) p.line(contour(y), contour(y + 6), 1, c.contour);
    }
    const auto road = c.coast.with_opacity(.56f);
    p.line(project({-293, -400}), project({-363, -56}), 2.5f, road);
    p.line(project({-479, -223}), project({-212, -155}), 2.5f, road);
    p.line(project({-213, -121}), project({-181, -311}), 2.5f, road);
    p.line(project({-340, -188}), project({-201, -242}), 2.5f, road);
}

void island(Painter& p, Point center, float scale, const ChartColors& c) {
    constexpr Point outline[]{{-37, -4}, {-17, -28}, {14, -25}, {35, -3}, {13, 26}, {-20, 21}, {-37, -4}};
    const auto old = p.push(center, scale);
    for (size_t i = 1; i < std::size(outline); ++i) {
        p.triangle({}, outline[i - 1], outline[i], c.land);
        p.line({}, outline[i], 1 / scale, c.land);
        p.line(outline[i - 1], outline[i], 1.5f / scale, c.coast);
    }
    p.set_transform(old);
}

void dashed(Painter& p, Point a, Point b, Color color, float dash) {
    const float length = std::hypot(b.x - a.x, b.y - a.y);
    auto point = [&](float d) {
        const float t = std::min(d / length, 1.f);
        return Point{std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)};
    };
    for (float d = 0; d < length; d += dash * 1.65f) p.line(point(d), point(d + dash), 2, color);
}

void drawBay(Painter& p, Rect r, const State& state, chart::Rendering& map, double resolution,
             float controlSize) {
    const auto& c = colors[static_cast<int>(state.mode)];
    const float scale = float(initialScale / resolution);
    auto screen = [&](chart::GeoPosition geo) {
        const auto pt = map.geoToScreen(geo);
        return Point{float(pt.x), float(pt.y)};
    };
    const Point boat = screen(state.boat.position);
    auto at = [=](float x, float y) { return Point{boat.x + x * scale, boat.y + y * scale}; };
    Painter::Clip clip(p, r);
    p.box(r, 0, c.water);
    shore(p, r, boat, scale, 1, c);
    shore(p, r, boat, scale, -1, c);
    island(p, at(-128, 126), scale, c);
    island(p, at(124, -151), scale * 1.18f, c);
    if (scale >= .75f) {
        // Keep whole labels clear of the viewport edges, badge, scale and controls.
        auto label = [&](const char* text, Point center, float size, Color ink, bool bold = false) {
            const float half = p.measure(text, size, bold) / 2 + 4;
            const float left = center.x - half, right = center.x + half;
            const float top = center.y - size * .65f, bottom = center.y + size * .65f;
            if (left < r.x || right > r.right() || top < r.y || bottom > r.bottom()) return;
            if ((left < r.x + 174 && top < r.y + 44) || (left < r.x + 126 && bottom > r.bottom() - 58))
                return;
            if (right > r.right() - controlSize - 14 &&
                (top < r.y + controlSize + 14 || bottom > r.bottom() - 2 * controlSize - 14))
                return;
            p.text(text, center, size, ink, Align::center, bold);
        };
        label("N O R T H   B A Y", at(-21, -112), 15, c.label);
        label("South Head", at(282, 147), 14, c.coast, true);
        if (state.soundings) {
            struct Sounding {
                float x, y;
                const char* depth;
            };
            constexpr Sounding depths[]{{-246, -30, "4.5"},  {-175, 4, "6.4"},   {-108, -176, "8.2"},
                                        {-77, -54, "11.8"},  {-150, 51, "9.2"},  {-60, 91, "14.1"},
                                        {42, -72, "18.2"},   {35, -181, "16.4"}, {215, -88, "8.4"},
                                        {258, -127, "12.7"}, {152, -8, "7.8"},   {66, 100, "9.6"},
                                        {139, 132, "3.2"},   {-24, 171, "15.6"}, {321, -49, "5.6"}};
            for (auto d : depths) label(d.depth, at(d.x, d.y), 13, c.label);
        }
    }
    const auto a = at(-189, 83), b = at(139, -68);
    dashed(p, at(-236, 238), a, c.track, 11);
    dashed(p, a, b, c.track, 11);
    dashed(p, b, at(292, -281), c.track, 11);
    for (auto q : {a, b}) p.disc(q, 5, c.water, c.track, 2);
    for (int sign : {-1, 1}) {
        const auto [x, y] = sign > 0 ? at(94, -35) : at(-132, 22);
        auto ink = sign > 0 ? rgb(0x148357) : rgb(0xc83334);
        p.disc({x, y + 5}, 3, ink);
        p.triangle({x, y - 10}, {x - 6, y + 2}, {x + 6, y + 2}, ink);
    }
    const float bearing = float(state.boat.cog);
    dashed(p, boat, polar(boat, 80, bearing), c.vessel, 6);
    p.disc(boat, 25, c.vessel.with_opacity(.13f), c.vessel, 1);
    const auto nose = polar(boat, 21, bearing);
    const auto tail = polar(boat, 7, bearing + 180);
    for (int side : {-1, 1}) {
        const auto wing = polar(boat, 18, bearing + side * 144);
        p.triangle(wing, nose, tail, c.vessel);
        p.line(wing, nose, 2, state.mode == Mode::night ? rgb(0xedd0bc) : rgb(0xffffff));
        p.line(wing, tail, 2, state.mode == Mode::night ? rgb(0xedd0bc) : rgb(0xffffff));
    }
    const float nmPerPixel = float(map.metersPerPixel() / 1852);
    const float target = 62 * nmPerPixel;
    const float step = std::pow(10.f, std::floor(std::log10(target)));
    const float distance = step * (target / step < 1.5f   ? 1
                                   : target / step < 3.5f ? 2
                                   : target / step < 7    ? 5
                                                          : 10);
    const float bar = distance / nmPerPixel;
    const auto ink = state.mode == Mode::night ? rgb(0xdbc0b1) : rgb(0xf2f7fb);
    const auto surface = rgb(0x102a3c);
    p.box({r.x + 12, r.y + 12, 158, 28}, 6, surface);
    p.text("CHART PLACEHOLDER", {r.x + 91, r.y + 26}, 12, ink);
    const float x = r.x + 22, y = r.bottom() - 23;
    p.box({x - 10, y - 31, bar + 20, 42}, 6, surface);
    p.text(number(distance, distance < .1f ? 2
                            : distance < 1 ? 1
                                           : 0)
               .add(" NM"),
           {x + bar / 2, y - 17}, 12, ink);
    p.line({x, y}, {x + bar, y}, 2, ink);
    for (float end : {x, x + bar}) p.line({end, y}, {end, y - 5}, 2, ink);
}
} // namespace

void Helm::addChart() {
    const Rect r = area.chart;
    ui.add<Bay>(
          [this](Painter& p, Rect b, const Theme&) {
              if (!vulkan && model.page == Page::radar) {
                  p.box(b, 0, ui.theme().panel);
                  p.text("Chart unavailable", middle(b), 16, ui.theme().muted);
                  return;
              }
              auto& map = engine->rendering();
              if (!vulkan) drawBay(p, b, model, map, view().metersPerPixel, 48 * area.scale);
              if (model.mark) {
                  Painter::Clip clip(p, b);
                  const auto pt = map.geoToScreen(*model.mark);
                  const Point q{float(pt.x), float(pt.y)};
                  p.ring(q, 29, 4, rgb(0xe43b45));
                  p.box({q.x - 24, q.y + 31, 48, 23}, 5, rgb(0xb32333));
                  p.text("MOB", {q.x, q.y + 42}, 14, rgb(0xffffff), Align::center, true);
              }
          },
          [this](Point delta) { pan(delta); }, [this](double factor, Point anchor) { zoom(factor, anchor); })
        .set_bounds(r);

    const float size = 48 * area.scale;
    for (int i = 0; i < 3; ++i) {
        const float y = i == 0 ? r.y + 9 : r.bottom() - 9 - (3 - i) * size;
        const char* label = i == 0 ? "Reset view" : i == 1 ? "Zoom in" : "Zoom out";
        ui.add<HelmButton>(
              label,
              [i](Painter& p, Rect b, const Theme& t) {
                  p.box(b.inset(2), 9, t.panel);
                  const auto [x, y] = middle(b);
                  if (i == 0) {
                      p.text("N", {x, y - 8}, 12, t.text);
                      p.triangle({x, y + 1}, {x - 5, y + 12}, {x + 5, y + 12}, t.blue);
                  } else {
                      p.line({x - 7, y}, {x + 7, y}, 2.2f, t.text);
                      if (i == 1) p.line({x, y - 7}, {x, y + 7}, 2.2f, t.text);
                  }
              },
              [this, i, r] {
                  if (!i)
                      reset();
                  else
                      zoom(i == 1 ? 2 : .5, middle(r));
              })
            .set_bounds({r.right() - size - 9, y, size, size});
    }
}

void Helm::addInstruments() {
    const Rect r = area.instruments;
    const bool below = area.portrait;
    const auto& boat = model.boat;
    if (model.page == Page::data) {
        ui.add<Illustration>([=, this](Painter& p, Rect b, const Theme& t) {
              p.box(b, 0, t.panel);
              constexpr const char* labels[]{"SOG", "COG", "DEPTH", "APP WIND"};
              constexpr const char* units[]{"kn", "°T", "m", "kn"};
              const Text values[]{number(boat.sog, 1), Text().add_padded(boat.cog, 3), number(boat.depth, 1),
                                  number(boat.windSpeed, 1)};
              const float w = below ? r.width / 2 : r.width, h = below ? r.height / 2 : r.height / 4;
              for (int i = 0; i < 4; ++i) {
                  const float x = b.x + (below ? i % 2 * w : 0), y = b.y + (below ? i / 2 : i) * h;
                  if (below ? i >= 2 : i > 0) p.line({x + 12, y}, {x + w - 12, y}, 1, t.border);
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
    const float w = below ? r.width / 2 : r.width, h = below ? r.height : r.height / 2;
    ui.add<Illustration>([=](Painter& p, Rect b, const Theme& t) {
          p.box(b, 0, t.panel);
          if (below)
              p.line({b.x + w, b.y + 12}, {b.x + w, b.bottom() - 12}, 1, t.border);
          else
              p.line({b.x + 14, b.y + h}, {b.right() - 14, b.y + h}, 1, t.border);
      }).set_bounds(r);
    auto& speed = ui.add<CircularGauge>();
    auto& wind = ui.add<WindAngleGauge>();
    speed.set_range(0, 12);
    speed.set_value(boat.sog);
    speed.set_title("SOG");
    speed.set_unit("KNOTS");
    wind.set_title("APP WIND");
    wind.set_unit("");
    wind.set_angle_deg(boat.windAngle);
    wind.set_speed_kn(boat.windSpeed);
    wind.set_range(-150, 150);
    wind.set_zones({{-150, -20, &Theme::port}, {20, 150, &Theme::starboard}});
    auto dial = std::make_shared<Theme>(ui.theme());
    dial->font_scale = 1.15f;
    dial->face = dial->background;
    for (CircularGauge* gauge : std::array<CircularGauge*, 2>{&speed, &wind}) {
        const bool sog = gauge == &speed;
        gauge->set_theme(dial);
        gauge->set_card_visible(false);
        auto style = gauge->style();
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
        gauge->set_style(style);
        gauge->set_bounds({r.x + (!sog && below ? w : 0), r.y + (!sog && !below ? h : 0), w, h});
    }
}
} // namespace helm
