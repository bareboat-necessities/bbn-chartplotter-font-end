/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "ui/drawing.hpp"
#include "connections/labels.hpp"

#include <uwd/controls/button.hpp>

#include <array>
#include <cstdio>
#include <ctime>
#include <format>

namespace helm {
using namespace uwd;

Theme palette(Mode mode) {
    auto t = Theme::dusk();
    t.background = rgb(0x0b1b28);
    t.panel = rgb(0x102a3d);
    t.face = rgb(0x203d50);
    t.border = rgb(0x3f6074);
    t.muted = rgb(0xaec6d4);
    t.blue = rgb(0x55e1d5);
    t.red = rgb(0xff796e);
    if (mode == Mode::dusk) {
        t.background = rgb(0x0b1622);
        t.panel = rgb(0x152237);
        t.face = rgb(0x213348);
        t.text = rgb(0xe2e8ef);
        t.blue = rgb(0x53cfc6);
        t.muted = rgb(0xa4b5c7);
    } else if (mode == Mode::night) {
        t.background = rgb(0x060b12);
        t.panel = rgb(0x0a141e);
        t.face = rgb(0x282431);
        t.text = rgb(0xe2bba8);
        t.muted = rgb(0xbf988a);
        t.border = rgb(0x493944);
        t.tick = t.muted;
        t.blue = rgb(0x66bcb6);
        t.port = t.red = rgb(0xe17170);
        t.starboard = t.green = rgb(0x4ea38d);
        t.amber = rgb(0xe0a474);
    }
    return t;
}

namespace {
const char* gpsLabel(const State& model) {
    if (model.replay) return model.position() ? "Voyage replay" : "Replay · no fix";
    if (!model.gps) return "Simulated data";
    switch (model.gps->status) {
    case gpsd::Status::searching: return "Searching for GPSD";
    case gpsd::Status::valid:
        if (model.readings && model.readings->data[vessel::Q::Position].source != vessel::gpsSource)
            return "GNSS";
        return "GPSD";
    case gpsd::Status::noFix: return "No GPS fix";
    case gpsd::Status::stale: return "Stale GPS fix";
    case gpsd::Status::ambiguous: return "Multiple GPSD sources";
    case gpsd::Status::disabled: return "GPS off";
    default: return "GPS disconnected";
    }
}

std::string positionText(chart::GeoPosition position) {
    const double lat = std::abs(position.latitude), lon = std::abs(position.longitude);
    char text[64];
    std::snprintf(text, sizeof text, "%02d° %05.2f' %c  ·  %03d° %05.2f' %c", int(lat), (lat - int(lat)) * 60,
                  position.latitude >= 0 ? 'N' : 'S', int(lon), (lon - int(lon)) * 60,
                  position.longitude >= 0 ? 'E' : 'W');
    return text;
}
constexpr std::array titles{"BBN Chartplotter", "Chart", "Chart + Gauges", "Chart + Data", "Radar"};
constexpr std::array launchers{"Chart",        "Chart + Gauges", "Chart + Data", "Autopilot",
                               "Anchor Watch", "Display Mode",   "Settings",     "Power Off"};
constexpr std::array hints{"Full screen", "Split display", "Compact instruments"};

void modeIcon(Painter& p, Mode mode, Rect r, const Theme& t) {
    if (mode != Mode::dusk) {
        p.icon(mode == Mode::night ? Icon::clear_night : Icon::clear_day, r,
               mode == Mode::night ? rgb(0xa8ace9) : t.amber);
        return;
    }
    auto old = p.push({r.x, r.y}, r.width / 32);
    const Color c = rgb(0xf7985f);
    p.arc({16, 18}, 8, 2, -90, 90, c, false);
    for (int a = -70; a <= 70; a += 35) p.radial_tick({16, 18}, a, 15, 12, 2, c);
    for (int i = 0; i < 3; ++i) p.line({2.f + i * 4, 18.f + i * 5}, {30.f - i * 4, 18.f + i * 5}, 2, c);
    p.set_transform(old);
}

void tile(Painter& p, int i, Rect r, Mode mode, const Theme& t) {
    static constexpr Color colors[]{rgb(0x1473a5), rgb(0x10857e), rgb(0x5263a6), rgb(0x1d6991),
                                    rgb(0x197c70), rgb(0xa86d2e), rgb(0x384f65), rgb(0x384f65)};
    auto old = p.push({r.x, r.y}, r.width / 100);
    const auto ink = t.text;
    p.box({0, 4, 100, 100}, 23, rgb(0x000408).with_opacity(.48f));
    p.box({0, 0, 100, 100}, 23, colors[i]);
    if (mode != Mode::day)
        p.box({0, 0, 100, 100}, 23, t.background.with_opacity(mode == Mode::night ? .54f : .21f));
    if (i == 1 || i == 2) {
        p.line({49, 22}, {49, 78}, 2.4f, ink);
        p.line({9, 53}, {16, 48}, 2.6f, ink);
        p.line({16, 48}, {20, 36}, 2.6f, ink);
        p.line({20, 36}, {30, 33}, 2.6f, ink);
        p.line({30, 33}, {32, 22}, 2.6f, ink);
        p.triangle({35, 40}, {26, 62}, {35, 57}, ink);
        p.triangle({35, 40}, {35, 57}, {44, 62}, ink);
        if (i == 1) {
            p.ring({66, 38}, 10, 2.4f, ink);
            p.ring({66, 62}, 10, 2.4f, ink);
            p.line({66, 38}, {72, 32}, 2.3f, ink);
            p.line({66, 62}, {60, 56}, 2.3f, ink);
        } else {
            p.text("6.4", {62, 32}, 11, ink, Align::left, true);
            p.text("038", {62, 50}, 11, ink, Align::left, true);
            p.text("8.2", {62, 68}, 11, ink, Align::left, true);
            for (float y : {41.f, 59.f}) p.line({54, y}, {82, y}, 2, ink);
        }
    } else if (i == 6) {
        p.ring({50, 50}, 13, 5, ink);
        auto point = [](int k) { return polar({50, 50}, k % 4 < 2 ? 31.f : 25.f, k * 11.25f - 5.625f); };
        for (int k = 0; k < 32; ++k) p.line(point(k), point(k + 1), 5, ink);
    } else if (i == 7) {
        p.arc({50, 52}, 26, 6, 30, 330, ink, true);
        p.line({50, 22}, {50, 49}, 6, ink);
    } else {
        const Icon symbol = i == 0   ? Icon::chart
                            : i == 3 ? Icon::command_autopilot
                            : i == 4 ? Icon::anchorwatch
                                     : Icon::clear_day;
        p.icon(symbol, {14, 14, 72, 72}, ink);
        if (i == 4)
            for (int a = 0; a < 360; a += 18) p.arc({50, 50}, 36, 2, float(a), a + 8.f, ink, false);
    }
    p.set_transform(old);
}

void waves(Painter& p, Rect r, const Theme& t) {
    Painter::Clip clip(p, r);
    p.box(r, 0, t.panel);
    const auto line = t.blue.with_opacity(.1f);
    const Point c{r.width * .875f, r.y + r.height * .1f};
    for (float radius : {r.width * .1f, r.width * .12f}) p.ring(c, radius, 1, line);
    p.line({c.x - 120, c.y}, {c.x + 120, c.y}, 1, line);
    p.line({c.x, c.y - 120}, {c.x, c.y + 120}, 1, line);
    for (int i = 0; i < 17; ++i) {
        auto point = [&](float f) {
            return Point{r.width * f,
                         r.y + r.height * (.46f + .035f * i - .38f * std::cos(3.9f * f - .04f * i))};
        };
        for (int k = 0; k < 72; ++k) p.line(point(k / 72.f), point((k + 1) / 72.f), 1, line);
    }
}
} // namespace

void Helm::addHome() {
    const auto r = area.body;
    const bool narrow = area.compact;
    const float space = std::min(r.width, 800 * area.scale);
    const float center = middle(r).x;
    const float split = r.y + r.height * (narrow ? .5f : .66f);
    ui.add<Illustration>([=](Painter& p, Rect b, const Theme& t) {
          waves(p, b, t);
          p.text("Choose your display", {center, r.y + r.height * (narrow ? .065f : .115f)},
                 narrow ? 21 : space * .033f, t.text);
          p.line({center - space * .39f, split}, {center + space * .39f, split}, 1, t.border);
      }).set_bounds(r);
    const int firstAction = model.equipment.autopilot ? 3 : 4;
    for (int i = 0; i < 8; ++i) {
        const bool primary = i < 3;
        if (!primary && i < firstAction) continue;
        const float step = narrow ? space / 3 : space * (primary ? .236f : .175f);
        const float h = primary ? split - r.y - r.height * (narrow ? .13f : .19f)
                                : (r.bottom() - split) / (narrow ? 2 : 1);
        const int row = narrow && i >= 6 ? 1 : 0;
        // In compact mode Radar shares the last row with Settings and Power Off.
        const float midpoint = primary ? 1.f
                               : row   ? (scope ? 7.f : 6.5f)
                                       : (firstAction + (narrow ? 5 : 7)) * .5f;
        const float x = center + step * (i - midpoint);
        const float y = primary ? split - h : split + h * row;
        const float side = std::min(h * (primary ? .59f : .53f), step * (primary ? .74f : .56f));
        auto& button = ui.add<HelmButton>(
            launchers[i],
            [=, this](Painter& p, Rect b, const Theme& t) {
                const float scale = area.scale;
                const float top = y + (h - side - (primary && !narrow ? 55 : 30) * scale) / 2;
                tile(p, i, {x - side / 2, top, side, side}, model.mode, t);
                p.text(launchers[i], {x, top + side + 20 * scale}, (primary ? 17 : 15) * scale, t.text,
                       Align::center, false, b.width - 6);
                if (primary && !narrow) p.text(hints[i], {x, top + side + 43 * scale}, 13 * scale, t.muted);
            },
            [this, i] {
                constexpr Panel actions[]{Panel::pilot, Panel::anchor, Panel::modes, Panel::settings,
                                          Panel::power};
                if (i < 3)
                    show(static_cast<Page>(i + 1));
                else
                    open(actions[i - 3]);
            });
        button.set_bounds({x - step / 2, y, step, h});
    }
    if (!scope) return;
    const float left = narrow ? r.width * 2 / 3 : r.width - 122 * area.scale;
    const float top = narrow ? split + (r.bottom() - split) / 2 : r.y + 12;
    ui.add<HelmButton>(
          "Radar",
          [](Painter& p, Rect b, const Theme& t) {
              p.box(b.inset(4), 9, t.face, t.blue, 1);
              const auto center = middle(b);
              Point q{center.x - 29, center.y};
              p.ring(q, 12, 1.4, t.blue);
              p.ring(q, 6, 1, t.blue);
              p.line(q, polar(q, 12, 50), 2, t.blue);
              p.disc(polar(q, 8, 270), 2, t.green);
              p.text("Radar", {center.x + 13, center.y}, 15, t.text);
          },
          [this] { show(Page::radar); })
        .set_bounds({left, top, r.width - left, narrow ? r.bottom() - top : 54});
}

void Helm::addHeader() {
    const auto w = ui.bounds().width, s = area.scale;
    const float h = area.body.y, y = h / 2;
    const auto mode = area.modeButton;
    const bool compact = area.compact;
    const bool home = model.page == Page::home;
    const auto title = titles[static_cast<int>(model.page)];
    if (vulkan)
        ui.add<Illustration>([](Painter& p, Rect b, const Theme& t) {
              p.box(b, 0, t.background);
          }).set_bounds({0, 0, w, h});
    auto& homeButton = ui.add<HelmButton>(
        "Home",
        [=, this](Painter& p, Rect b, const Theme& t) {
            if (model.mobWarning != MobWarning::none) {
                const bool unsaved = model.mobWarning == MobWarning::unsaved;
                p.text(unsaved ? "MOB unsaved" : "Old MOB may", {middle(b).x, y - 9}, 14, t.red,
                       Align::center, true, b.width - 4);
                p.text(unsaved ? "Retrying" : "return on restart", {middle(b).x, y + 9}, 13, t.amber,
                       Align::center, true, b.width - 4);
                return;
            }
            for (int i = 0; i < 4; ++i)
                p.box({(18.f + (i % 2) * 11) * s, y + (-9.f + (i / 2) * 11) * s, 7 * s, 7 * s}, 1.5f * s, {},
                      t.blue, 1.6f * s);
            if (compact && w < 440)
                p.text(home ? "BBN" : "Home", {51, y}, 15, t.text, Align::left, true);
            else if (home && !compact) {
                p.text("BBN", {54 * s, y}, 18 * s, t.blue, Align::left, true);
                p.text("Chartplotter", {99 * s, y}, 18 * s, t.text, Align::left, true);
            } else
                p.text(title, {53 * s, y}, 16 * s, t.text, Align::left, false, b.width - 56 * s);
        },
        [this] { show(Page::home); });
    homeButton.set_bounds({0, 0, mode.x - (compact ? 74 : 153 * s), h});

    ui.add<HelmButton>("Alarms", [=, this](Painter& p, Rect b, const Theme& t) {
          auto first = alarmService.first();
          const auto color = alarmService.soundFailed() ? t.red : first ?
              first->event.severity >= alarms::Severity::danger ? t.red : t.amber : t.blue;
          p.box(b.inset(3), 7, t.face, color, 1);
          const auto line = alarmService.soundFailed() ? "Sound failed" :
                            first ? "Alarms " + std::to_string(alarmService.size()) : "Alarms";
          p.text(line, {middle(b).x, y - 9}, 13, color, Align::center, true, b.width - 9);
          const auto status = vesselData.playback();
          std::string detail = status.error ? (model.replay ? "REPLAY ERR" : "REC ERR") :
                               status.recording ? "REC" : model.replay ? "REPLAY" :
                               first ? first->event.message : !model.gps ? "DEMO" : model.position() ? "GPS" : "NO FIX";
          if (!compact && !first) {
              char clock[16] = "--:--";
              auto now = std::time(nullptr);
              if (auto utc = std::gmtime(&now)) std::strftime(clock, sizeof clock, "%H:%MZ", utc);
              detail += std::string("  ·  ") + clock;
          }
          p.text(detail, {middle(b).x, y + 9}, 12, t.text, Align::center, false, b.width - 9);
      }, [this] { open(model.panel == Panel::alarms ? Panel::none : Panel::alarms); })
        .set_bounds({homeButton.bounds().right(), 0, mode.x - homeButton.bounds().right(), h});

    const std::string name = modeNames[static_cast<int>(model.mode)];
    ui.add<HelmButton>(
          "Display Mode - " + name,
          [=, this](Painter& p, Rect b, const Theme& t) {
              p.box(b.inset(3 * s), 8 * s, t.face);
              modeIcon(p, model.mode, {b.x + 10 * s, y - 14 * s, 28 * s, 28 * s}, t);
              p.text(name, {b.x + (compact ? 60 : 67) * s, y}, 15 * s, t.text);
              if (!compact) {
                  const float x = b.right() - 19 * s;
                  p.line({x - 5 * s, y - 2 * s}, {x, y + 3 * s}, 2 * s, t.muted);
                  p.line({x, y + 3 * s}, {x + 5 * s, y - 2 * s}, 2 * s, t.muted);
              }
          },
          [this] { open(model.panel == Panel::modes ? Panel::none : Panel::modes); })
        .set_bounds(mode);

    ui.add<HelmButton>(
          "MOB",
          [=, this](Painter& p, Rect b, const Theme& t) {
              const auto red = model.mode == Mode::day    ? rgb(0xcd2d39)
                               : model.mode == Mode::dusk ? rgb(0xb22838)
                                                          : rgb(0x942233);
              p.box(b.inset(3 * s), 8 * s, red, (model.mobActive || model.mark) ? t.text : Color{}, 2 * s);
              const float size = compact ? 23 : 34 * s;
              p.icon(Icon::mob, {b.x + 9 * s, y - size / 2, size, size}, t.text);
              p.text("MOB", {b.right() - (compact ? 8 : 12) * s, y}, (compact ? 15 : 18) * s, t.text,
                     Align::right, true);
          },
          [this] { open(Panel::mob); })
        .set_bounds(area.mobButton);

    if (model.page == Page::radar || model.panel == Panel::connections || model.panel == Panel::instruments) return;
    ui.add<Illustration>([=, this](Painter& p, Rect b, const Theme& t) {
          p.box(b, 0, t.background);
          const float cy = middle(b).y;
          const auto left = compact ? title
                            : home  ? "BBN  ·  Display selector"
                                    : model.position() ? positionText(*model.position()) : std::string("Position unavailable");
          p.text(left, {12 * s, cy}, 12 * s, t.muted, Align::left, false, w * .32f);
          p.text(gpsLabel(model), {w / 2, cy}, 12 * s, model.position() ? t.muted : t.amber,
                 Align::center, false, w * .35f);
          const bool marked = model.mobActive || model.mark;
          p.text(marked ? "MOB ACTIVE" : "Offline charts", {w - 14 * s, cy}, 12 * s,
                 marked ? t.red : t.muted, Align::right, marked);
      }).set_bounds({0, area.body.bottom(), w, 40 * s});
}

void Helm::addPanel() {
    const Panel panel = model.panel;
    const auto r = area.body;
    auto& shade = ui.add<Illustration>(
        [](Painter& p, Rect b, const Theme&) { p.box(b, 0, rgb(0x030c19).with_opacity(.66f)); });
    shade.set_bounds(r);
    if (panel == Panel::traffic) return addTraffic();
    if (panel == Panel::pilot && liveSession && !model.replay) return addPilot();
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (panel == Panel::forecast) return addForecast();
    if (panel == Panel::objects) return addObjects();
    if (panel == Panel::guidance || panel == Panel::nextLeg || panel == Panel::stopRoute)
        return addGuidance();
    if ((panel == Panel::anchor || panel == Panel::disarm) && liveSession && tools)
        return addAnchor();
#endif
    if (panel == Panel::alarms) return addAlarms();
    if (panel == Panel::limits || panel == Panel::limitKeypad) return addLimits();
    if (panel == Panel::modes) {
        shade.on_tap = [this] { open(Panel::none); };
        const float s = area.scale;
        const Rect menu{area.modeButton.right() - 270 * s, r.y + 5 * s, 270 * s, 186 * s};
        ui.add<Illustration>([](Painter& p, Rect b, const Theme& t) {
              p.box(b, 12, t.panel, t.border, 1.3f);
          }).set_bounds(menu);
        for (int i = 0; i < 3; ++i) {
            auto mode = static_cast<Mode>(i);
            const bool active = model.mode == mode;
            ui.add<HelmButton>(
                  modeNames[i],
                  [=](Painter& p, Rect b, const Theme& t) {
                      p.box(b, 8 * s, active ? t.blue.with_opacity(.23f) : t.face);
                      const float y = middle(b).y;
                      modeIcon(p, mode, {b.x + 14 * s, y - 17 * s, 34 * s, 34 * s}, t);
                      p.text(modeNames[i], {b.x + 70 * s, y}, 18 * s, t.text, Align::left);
                      if (active) {
                          p.line({b.right() - 40 * s, y}, {b.right() - 33 * s, y + 7 * s}, 3 * s, t.blue);
                          p.line({b.right() - 33 * s, y + 7 * s}, {b.right() - 20 * s, y - 8 * s}, 3 * s,
                                 t.blue);
                      }
                  },
                  [this, mode] { select(mode); })
                .set_bounds({menu.x + 9 * s, menu.y + (9 + 58 * i) * s, 252 * s, 52 * s});
        }
        return;
    }

    const float w = std::min(420.f, r.width - 24);
    const float x = middle(r).x, y = middle(r).y;
    const float extra = panel == Panel::settings ? 56.f : 0.f;
    const Rect card{x - w / 2, y - 123 - extra, w, 246 + extra};
    ui.add<Illustration>([=, this](Painter& p, Rect b, const Theme& t) {
          const bool alert = panel == Panel::mob || panel == Panel::clearMob || panel == Panel::confirmSetup;
          p.box(b, 16, t.panel, alert ? t.red : t.border, alert ? 3 : 1.5f);
          const char* title = "";
          std::string note;
          std::string value;
          switch (panel) {
          case Panel::pilot:
              title = "Autopilot  ·  STANDBY";
              note = "Demo heading only  ·  No steering output";
              value = std::to_string(model.heading) + "° T";
              break;
          case Panel::anchor:
              title = "Anchor Watch  ·  Radius";
              note = "Requires live GNSS and the full chart";
              value = std::to_string(model.radius) + " m";
              break;
          case Panel::confirmSetup:
              title = "Open setup?";
              note = "Monitoring continues during setup.";
              if (const auto alarm = topAlarm())
                  value = std::format("{} · {}", events().size(), alarm->event.message);
#ifndef CHART_API_CHART_CAMERA_ONLY
              else if (watch.guard())
                  value = "Anchor watch armed";
#endif
              else
                  value = "No active alarms";
              break;
          case Panel::settings:
              title = "Settings";
              break;
          case Panel::playback: {
              auto playback = vesselData.playback();
              title = "Voyage replay";
              char label[96];
              std::snprintf(label, sizeof label, "%.1f s   ·   %g×   ·   %s",
                            playback.position.count() / 1e6, playback.speed,
                            playback.error ? "Read error" : playback.ended ? "End" :
                            playback.paused ? "Paused" : "Playing");
              note = label;
              break;
          }
          case Panel::power:
              title = "Power Off";
              note = "Simulate shutdown?";
              value = "The device will stay on.";
              break;
          case Panel::sleeping:
              title = "Demo powered off";
              note = "Simulated shutdown complete";
              break;
          case Panel::mob:
              title = model.replay ? "REPLAY  ·  MAN OVERBOARD" : model.gps ? "MAN OVERBOARD" : "DEMO  ·  MAN OVERBOARD";
              note = model.mark ? "Position marked  ·  No alert sent" : "No current GPS fix  ·  No alert sent";
              value = model.mark ? positionText(*model.mark) : "No position recorded";
              break;
          case Panel::clearMob:
              title = "Clear MOB mark?";
              note = "This removes the saved position.";
              break;
          default: break;
          }
          p.text(title, {x, y - 84 - extra}, 22, alert ? t.red : t.text, Align::center, true, w - 26);
          p.text(note, {x, y - 44}, 15, t.muted, Align::center, false, w - 26);
          p.text(value, {x, y + 10}, 21, t.text, Align::center, true, w - 30);
      }).set_bounds(card);

    const auto close = [this] { open(Panel::none); };
    const auto button = [&](Rect b, const char* label, std::function<void()> action,
                            Button::Style style = Button::Style::plain) -> Button& {
        auto& control = ui.add<Button>(label, style);
        control.set_bounds(b);
        control.on_tap = std::move(action);
        return control;
    };
    const Rect full{card.x + 18, y + 55, w - 36, 50};
    const Rect left{full.x, full.y, full.width / 2 - 5, 50}, right{x + 5, full.y, left.width, 50};
    if (panel == Panel::pilot || panel == Panel::anchor) {
        for (int sign : {-1, 1}) {
            const float bx = sign < 0 ? full.x : full.right() - 68;
            button({bx, y - 15, 68, 50}, sign < 0 ? "-5" : "+5", [=, this] {
                if (panel == Panel::pilot)
                    model.heading = (model.heading + sign * 5 + 360) % 360;
                else
                    model.radius = std::clamp(model.radius + sign * 5, 5, 500);
                ui.invalidate();
            });
        }
        button(full, panel == Panel::pilot ? "Close" : "Close  ·  Watch unavailable", close);
#ifndef CHART_API_CHART_CAMERA_ONLY
    } else if (panel == Panel::confirmSetup) {
        button(left, "Cancel", close, Button::Style::primary);
        button(right, "Enter setup", [this] {
            if (canSetup && !chartBusy()) settings = true;
        }, Button::Style::danger);
#endif
    } else if (panel == Panel::settings) {
        button({right.x, y - 125, right.width, 48}, "Alarm limits", [this] { open(Panel::limits); });
        button({full.x, y - 125, left.width, 48}, "Instruments", [this] { open(Panel::instruments); });
        const auto boatTitle = boat::label("Boat data",boat::language());
        button({full.x, y - 69, model.replay ? left.width : full.width, 48}, model.replay ? "Voyage replay" : boatTitle.c_str(),
               [this] { open(model.replay ? Panel::playback : Panel::connections); });
        if (model.replay)
            button({right.x, y - 69, right.width, 48}, boatTitle.c_str(), [this] { open(Panel::connections); });
        const auto text = [this] { return model.soundings ? "Soundings on" : "Soundings off"; };
        Rect toggleBox{full.x, y - 15, full.width, 50};
#ifndef CHART_API_CHART_CAMERA_ONLY
        if (canSetup && !chartBusy()) {
            toggleBox.width = left.width;
            button({right.x, toggleBox.y, right.width, 50}, "Setup wizard", [this] { requestSetup(); });
        }
#endif
        auto& toggle = button(toggleBox, text(), {});
        toggle.on_tap = [this, &toggle, text] {
            auto options = engine->options().snapshot();
            options.display.soundings = !model.soundings;
            if (vulkan && !engine->options().apply(options)) return;
            model.soundings = options.display.soundings;
            toggle.set_text(text());
        };
        button(left, "Display Mode", [this] { open(Panel::modes); });
        button(right, "Done", close);
    } else if (panel == Panel::playback) {
        using namespace std::chrono_literals;
        auto status = vesselData.playback();
        auto& pause = button({left.x, y - 15, left.width, 50}, status.paused ? "Resume" : "Pause", {});
        pause.on_tap = [this, &pause] {
            bool paused = !vesselData.playback().paused;
            vesselData.pause(paused);
            pause.set_text(paused ? "Resume" : "Pause");
        };
        button({right.x, y - 15, right.width, 50}, "Speed", [this] {
            auto speed = vesselData.playback().speed;
            vesselData.speed(speed >= 16 ? .25 : speed * 2);
            ui.invalidate();
        });
        auto third = (full.width - 12) / 3;
        button({full.x, full.y, third, 50}, "-30 s", [this] { vesselData.seek(vesselData.playback().position - 30s); });
        button({full.x + third + 6, full.y, third, 50}, "+30 s", [this] { vesselData.seek(vesselData.playback().position + 30s); });
        button({full.right() - third, full.y, third, 50}, "Done", close);
    } else if (panel == Panel::power) {
        button(left, "Cancel", close);
        button(right, "Simulate off", [this] { open(Panel::sleeping); }, Button::Style::primary);
    } else if (panel == Panel::sleeping) {
        button(full, "Wake display", close);
    } else if (panel == Panel::mob) {
        button(left, "Dismiss", close);
        if (model.mark) button(right, "Clear mark...", [this] { open(Panel::clearMob); });
    } else if (panel == Panel::clearMob) {
        // A second tap at the previous location keeps the mark.
        button(right, "Keep mark", [this] { open(Panel::mob); });
        button(
            left, "Clear MOB",
            [this] {
                model.mark.reset();
                open(Panel::none);
            },
            Button::Style::danger);
    }
}
} // namespace helm
