/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "ui/drawing.hpp"
#ifndef CHART_API_CHART_CAMERA_ONLY
#include "tools.hpp"
#endif

#include <chart_api/chart/camera.hpp>
#include <array>
#include <numbers>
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
        auto label = [&](const std::string& text, Point center, float size, Color ink, bool bold = false) {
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
                float x, y, metres;
            };
            constexpr Sounding depths[]{{-246, -30, 4.5f},  {-175, 4, 6.4f},   {-108, -176, 8.2f},
                                        {-77, -54, 11.8f},  {-150, 51, 9.2f},  {-60, 91, 14.1f},
                                        {42, -72, 18.2f},   {35, -181, 16.4f}, {215, -88, 8.4f},
                                        {258, -127, 12.7f}, {152, -8, 7.8f},   {66, 100, 9.6f},
                                        {139, 132, 3.2f},   {-24, 171, 15.6f}, {321, -49, 5.6f}};
            for (auto d : depths) label(std::format("{:.1f}", depthScale().show(d.metres)), at(d.x, d.y), 13, c.label);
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
    const auto unit = distanceScale();
    const float perPixel = float(unit.show(map.metersPerPixel() / 1852));
    const float target = 62 * perPixel;
    const float step = std::pow(10.f, std::floor(std::log10(target)));
    const float distance = step * (target / step < 1.5f   ? 1
                                   : target / step < 3.5f ? 2
                                   : target / step < 7    ? 5
                                                          : 10);
    const float bar = distance / perPixel;
    const auto ink = state.mode == Mode::night ? rgb(0xdbc0b1) : rgb(0xf2f7fb);
    const auto surface = rgb(0x102a3c);
    p.box({r.x + 12, r.y + 12, 158, 28}, 6, surface);
    p.text("CHART PLACEHOLDER", {r.x + 91, r.y + 26}, 12, ink);
    const float x = r.x + 22, y = r.bottom() - 23;
    p.box({x - 10, y - 31, bar + 20, 42}, 6, surface);
    p.text(number(distance, distance < .1f ? 2
                            : distance < 1 ? 1
                                           : 0)
               .add(" ")
               .add(unit.symbol),
           {x + bar / 2, y - 17}, 12, ink);
    p.line({x, y}, {x + bar, y}, 2, ink);
    for (float end : {x, x + bar}) p.line({end, y}, {end, y - 5}, 2, ink);
}
} // namespace

void Helm::addChart() {
    const Rect r = area.chart;
    auto& surface = ui.add<Illustration>(
          [this](Painter& p, Rect b, const Theme&) {
              if (!vulkan && model.page == Page::radar) {
                  p.box(b, 0, ui.theme().panel);
                  p.text("Chart unavailable", middle(b), 16, ui.theme().muted);
                  return;
              }
              auto& map = engine->rendering();
              if (!vulkan) drawBay(p, b, model, map, view().metersPerPixel, 48 * area.scale);
              if (!vulkan && model.mark) {
                  Painter::Clip clip(p, b);
                  const auto pt = map.geoToScreen(*model.mark);
                  const Point q{float(pt.x), float(pt.y)};
                  p.ring(q, 29, 4, rgb(0xe43b45));
                  p.box({q.x - 24, q.y + 31, 48, 23}, 5, rgb(0xb32333));
                  p.text("MOB", {q.x, q.y + 42}, 14, rgb(0xffffff), Align::center, true);
              }
          });
    surface.set_bounds(r);
    surface.set_touch_enabled(false);
    addChartNotice();

#ifndef CHART_API_CHART_CAMERA_ONLY
    if (tools) addGuidanceButton();
    if (tools && model.page == Page::chart) {
        addAnchorChart();
        if (chartBusy() && !choosingAnchor) return;
        if (!choosingAnchor) ui.add<HelmButton>(
              "Weather", [](Painter& p, Rect b, const Theme& t) {
                  p.box(b.inset(2), 9, t.panel, t.border, 1);
                  p.text("Weather", middle(b), 15, t.text, Align::center, true);
              }, [this] { openForecast(); })
            .set_bounds({r.right() - 99 * area.scale, r.y + 64 * area.scale, 90 * area.scale, 48 * area.scale});
        if (!choosingAnchor && r.width >= 340 * area.scale) ui.add<HelmButton>(
              "Search", [](Painter& p, Rect b, const Theme& t) {
                  p.box(b.inset(2), 9, t.panel, t.border, 1);
                  p.text("Search", middle(b), 15, t.text, Align::center, true);
              }, [this] { open(Panel::search); })
            .set_bounds({r.x + 9 + 192 * area.scale, r.y + 9, 86 * area.scale, 48 * area.scale});
        if (!choosingAnchor && !tools->guidanceButton) ui.add<HelmButton>(
              "Routes", [](Painter& p, Rect b, const Theme& t) {
                  p.box(b.inset(2), 9, t.panel, t.border, 1);
                  p.text("Routes", middle(b), 15, t.text, Align::center, true);
              }, [this] { launchRoutes(); })
            .set_bounds({r.x + 9, r.y + 9, 86 * area.scale, 48 * area.scale});
    }
#endif
    if (model.page == Page::chart && r.width >= 260 * area.scale) {
        ui.add<HelmButton>(
              "Traffic", [](Painter& p, Rect b, const Theme& t) {
                  p.box(b.inset(2), 9, t.panel, t.border, 1);
                  p.text("Traffic", middle(b), 15, t.text, Align::center, true);
              }, [this] { openTraffic(); })
            .set_bounds({r.x + 9 + 96 * area.scale, r.y + 9, 86 * area.scale, 48 * area.scale});
    }
    const float size = 48 * area.scale;
    for (int i = 0; i < 3; ++i) {
        const float y = i == 0 ? r.y + 9 : r.bottom() - 9 - (3 - i) * size;
        const char* label = i == 0 ? "Reset view" : i == 1 ? "Zoom in" : "Zoom out";
        ui.add<HelmButton>(
              label,
              [this, i](Painter& p, Rect b, const Theme& t) {
                  p.box(b.inset(2), 9, t.panel);
                  const auto [x, y] = middle(b);
                  if (i == 0) {
                      const auto [right, up] = ::chart::viewBasis(view());
                      const float north = float(std::atan2(right.y, up.y) * 180 / std::numbers::pi);
                      p.text("N", polar({x, y}, 11, north), 12, t.text);
                      p.triangle(polar({x, y}, 3, north), polar({x, y}, 13, north - 155),
                                 polar({x, y}, 13, north + 155), t.blue);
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
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (!choosingAnchor) addQuery(); // Above the buttons
#endif
}

} // namespace helm
