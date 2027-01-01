/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "ui/drawing.hpp"
#include <uwd/controls/keyboard.hpp>
#include <uwd/controls/text_input.hpp>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <cstdio>
namespace helm {
using namespace uwd;
using radar::Intent;
using radar::Json;
using radar::Orientation;
using radar::Sheet;
using radar::ViewMode;
namespace {
class ScopeView : public Widget {
  public:
    ScopeView(Artwork draw, std::function<void(Point)> inspect)
        : artwork(std::move(draw)), inspect(std::move(inspect)) {}
  private:
    Artwork artwork;
    std::function<void(Point)> inspect;
    bool on_gesture(const Gesture& event) override {
        if (event.kind == Gesture::Kind::press) return true;
        if (event.kind != Gesture::Kind::tap) return false;
        inspect(event.position);
        return true;
    }
    void draw(Frame& frame) override { artwork(frame.paint, bounds(), frame.theme); }
};
std::string format(double n, int precision = 0) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.*f", precision, n);
    return buf;
}
std::string reading(const radar::State &s, const std::string &key) {
    if (!s.values.contains(key) || !s.values.at(key).contains("value")) return "--";
    auto &control = s.values.at(key);
    auto &v = control.at("value");
    if (!v.is_number()) return v.is_string() ? v.get<std::string>() : "--";
    if (key == "range") {
        auto unit = control.value("units", "m");
        auto divisor = unit == "m" ? 1852. : unit == "km" ? 1.852 : unit == "nm" ? 1. : 0.;
        return divisor ? format(v.get<double>() / divisor, 2) + " NM" : "--";
    }
    auto def = s.definitions.value(key, Json::object());
    auto text = format(v, 1);
    if (def.contains("descriptions") && def.at("descriptions").is_object())
        text = def.at("descriptions").value(format(v), text);
    else if (def.value("units", "") == "rad")
        text = format(v.get<double>() / radians_per_degree) + "°";
    else
        text = format(v) + def.value("units", "");
    return (control.value("auto", false) ? "Auto " : "") + text;
}
} // namespace

void Helm::addRadar() {
    auto &d = *scope;
    auto &s = d.data;
    const auto side = d.side;
    auto button = [&](std::string label, Rect r, std::function<void()> action, bool selected = false,
                      bool enabled = true) {
        auto &btn = ui.add<HelmButton>(
            label,
            [=](Painter &p, Rect b, const Theme &t) {
                p.box(b.inset(2), 7, selected ? t.blue : t.face);
                p.text(label, middle(b), 15,
                       selected  ? t.background
                       : enabled ? t.text
                                 : t.muted,
                       Align::center, selected, b.width - 11);
            },
            [this, action = std::move(action)] {
                action();
                scope->rebuild = true;
            });
        btn.set_bounds(r);
        btn.set_enabled(enabled);
    };
    auto text = [&](std::string label, Rect r) {
        ui.add<Illustration>([=](Painter &p, Rect b, const Theme &t) {
              p.text(label, middle(b), 15, t.text, Align::center, false, b.width - 10);
          }).set_bounds(r);
    };
    if (!d.scope.empty())
        ui.add<ScopeView>([this](Painter &p, Rect b, const Theme &t) {
              scope->draw(p, b, t, int(model.mode), &trafficLayer.contacts);
          }, [this](Point p) {
              overlap.clear();
              for (const auto& r : scope->tracks) {
                  auto q = scope->point(*r);
                  if (q && std::hypot(p.x - q->x, p.y - q->y) <= 16 &&
                      trafficLayer.contacts.tracks.contains(r->id)) overlap.push_back(r->id);
              }
              if (overlap.empty()) return;
              trafficLayer.contacts.selected = overlap.front();
              trafficDetails = true;
              trafficMore = false;
              nextTraffic = {};
              open(Panel::traffic);
          }).set_bounds(d.scope);
    ui.add<Illustration>([](Painter &p, Rect b, const Theme &t) { p.box(b, 0, t.panel); }).set_bounds(side);
    if (d.sheet != Sheet::source && (!d.chart.empty() || !d.scope.empty())) {
        ui.add<Illustration>([this](Painter &p, Rect b, const Theme &t) {
              auto &s = scope->data;
              p.box(b, 0, t.background);
              auto line = !scope->resetNotice.empty() && radar::Clock::now() < scope->noticeUntil
                              ? scope->resetNotice : scope->status();
              if (!s.alarms.empty()) line += "  " + s.alarms.begin().value().value("message", "Alarm");
              if (!s.command.empty()) line += "  " + s.command;
              if (s.rejected || s.dropped) line += "  Drops " + std::to_string(s.dropped + s.rejected);
              if (scope->view == ViewMode::overlay && !vulkan) line = "Overlay unavailable · camera only";
              if (model.mark) line = "MOB · " + line;
              p.text(line, middle(b), 13, (!s.alarms.empty() || !scope->reason.empty()) ? t.amber : t.text,
                     Align::center, false, b.width - 6);
          }).set_bounds({0, area.body.y, !area.compact && side.x > 0 ? side.x : area.body.width, 36});
    }
    const int count = area.compact ? 2 : 3;
    ui.add<Illustration>([](Painter &p, Rect b, const Theme &t) {
          p.box(b, 0, t.background);
      }).set_bounds(d.footer);
    for (int i = 0; i < count; ++i) {
        auto mode = i == 0 ? ViewMode::overlay : i == 1 ? ViewMode::scope : ViewMode::split;
        float width = d.footer.width / count;
        button(
            i == 0   ? "Overlay"
            : i == 1 ? "Radar"
                     : "Split",
            {i * width, d.footer.y, width, d.footer.height},
            [&d, mode] {
                d.view = mode;
                d.sheet = Sheet::main;
                d.showControls = false;
                d.confirmation.reset();
            },
            mode == d.view && d.sheet != Sheet::source, mode == ViewMode::scope || vulkan);
    }
    const float x = side.x + 6, w = side.width - 12, y = side.y;
    auto row = [=](int i, int col = 0, int cols = 1) { return Rect{x + w * col / cols, y + i * 48, w / cols, 48}; };
    auto close = [&d] {
        d.sheet = Sheet::main;
        d.showControls = false;
        d.confirmation.reset();
        d.save();
    };
    auto choose = [&d](Sheet sheet) {
        d.sheet = sheet;
        d.showControls = true;
        if (sheet == Sheet::source) d.search = {d.selection.root, {}};
    };
    auto command = [&d](Intent cmd) {
        if (!radar::allowed(d.data, cmd)) return;
        d.confirmation = std::move(cmd);
        d.sheet = Sheet::confirm;
    };
    if (d.sheet == Sheet::source) {
        text("Radar server · monitoring paused", row(0));
        auto &inputField = ui.add<TextInput>(d.draft);
        inputField.set_bounds({x, y + 48, w - 90, 48});
        inputField.set_max_length(320);
        inputField.on_change = [&d](std::string_view value) { d.draft = value; };
        auto find = [&d] {
            while (!d.draft.empty() && d.draft.back() == '/') d.draft.pop_back();
            if (d.draft.find_first_of("@?# \n\t") != std::string::npos || d.draft.empty()) return;
            if (d.draft.find("://") == std::string::npos) d.draft = "http://" + d.draft;
            d.search = {d.draft, {}};
            d.rebuild = true;
        };
        inputField.on_submit = find;
        button("Find", {x + w - 90, y + 48, 90, 48}, find);
#ifdef HELM_AVAHI
        button("Browse", row(2, 3, 4), [&d] { d.search = {"mdns", {}}; });
#endif
        button("Local", row(2, 0, 4), [&d, find] {
            d.draft = "http://localhost:6502";
            find();
        });
        button("Sim", row(2, 1, 4), [&d, close] {
            d.selection = {};
            close();
        });
        button("Close", row(2, 2, 4), close);
        text(s.connection + "   " + d.search.root, row(3));
        int per = std::max(1, int(side.height / 48) - 5);
        if (d.sourceIndex >= s.radars.size() + s.roots.size()) d.sourceIndex = 0;
        for (unsigned i = d.sourceIndex; i < s.roots.size() && i < d.sourceIndex + per; ++i) {
            auto root = s.roots[i];
            button(root, row(4 + i - d.sourceIndex), [&d, root, find] {
                d.draft = root;
                find();
            });
        }
        if (s.roots.size() > size_t(per)) button("More servers", row(4 + per), [&d, per] { d.sourceIndex += per; });
        int i = 0;
        for (auto &[id, info] : s.radars.items()) {
            if (i >= int(d.sourceIndex) && i < int(d.sourceIndex) + per)
                button(
                    id + "  " + info.value("name", "") + (info.value("replay", false) ? " · Replay" : ""),
                    row(4 + i - d.sourceIndex),
                    [&d, id, close] {
                        d.selection = {d.search.root, id};
                        d.splitChannel.clear();
                        close();
                    },
                    id == d.selection.id);
            ++i;
        }
        if (i > per) button("More scanners", row(4 + per), [&d, per] { d.sourceIndex += per; });
        ui.add<Keyboard>();
        return;
    }
    if (side.height <= 56) {
        if (area.compact) {
            button("Source", row(0, 0, 3), [=] { choose(Sheet::source); });
            button("EBL / VRM", row(0, 1, 3), [=] { choose(Sheet::measure); });
            button("Controls", row(0, 2, 3), [&d] { d.showControls = true; });
        } else {
            for (int i = 0; i < 3; ++i) {
                std::string key = i == 0 ? "range" : i == 1 ? "gain" : "sea";
                button((i == 0   ? ""
                        : i == 1 ? "Gain  "
                                 : "Sea  ") +
                           reading(s, key),
                       row(0, i, 4), [&d] { d.showControls = true; });
            }
            button("Controls", row(0, 3, 4), [&d] { d.showControls = true; });
        }
        return;
    }
    if (d.sheet == Sheet::confirm && d.confirmation) {
        auto cmd = *d.confirmation;
        text("Confirm equipment command", row(0));
        text(d.selection.id, row(1));
        text(cmd.action == Intent::acquire  ? "Acquire target"
             : cmd.action == Intent::cancel ? "Cancel R" + cmd.key
             : cmd.key == "power"           ? (cmd.body["value"] == 2 ? "TRANSMIT" : "STANDBY")
                                            : cmd.key,
             row(2));
        text(cmd.body.dump(), row(3));
        button("Cancel", row(5, 0, 2), close);
        button(
            "Confirm", row(5, 1, 2),
            [&d, cmd] {
                d.client.send(cmd);
                d.confirmation.reset();
                d.sheet = Sheet::main;
            },
            false, radar::allowed(s, cmd) && (cmd.action != Intent::acquire || d.north));
        return;
    }
    auto stepper = [&](Rect r, std::string label, std::function<void(int)> change, bool enabled = true,
                       float pct = -1.f) {
        auto left = r, right = r;
        left.width = right.width = 48;
        right.x = r.right() - 48;
        button("-", left, [=] { change(-1); }, false, enabled);
        button("+", right, [=] { change(1); }, false, enabled);
        r.x += 50;
        r.width -= 100;
        ui.add<Illustration>([=](Painter &p, Rect b, const Theme &t) {
              auto q = middle(b);
              if (pct >= 0) {
                  q.y -= 6;
                  p.box({b.x + 4, b.bottom() - 12, b.width - 8, 4}, 2, t.border);
                  auto width = (b.width - 8) * std::clamp(pct, 0.f, 1.f);
                  p.box({b.x + 4, b.bottom() - 12, width, 4}, 2, t.blue);
                  p.disc({b.x + 4 + width, b.bottom() - 10}, 5, t.text);
              }
              p.text(label, q, 14, t.text, Align::center, false, b.width - 4);
          }).set_bounds(r);
    };
    auto control = [&](std::string key, Rect b, std::string label) {
        auto def = s.definitions.value(key, Json::object());
        auto v = s.values.value(key, Json::object());
        bool known = v.contains("value") && v.at("value").is_number();
        double value = known ? v.at("value").get<double>() : 0;
        double lo = def.value("minValue", 0.), hi = def.value("maxValue", 100.);
        stepper(
            b, label + reading(s, key),
            [=](int sign) {
                auto choices = def.value("validValues", Json::array());
                double target = value;
                if (!choices.empty()) {
                    std::vector<double> values = choices.get<std::vector<double>>();
                    std::ranges::sort(values);
                    if (sign > 0) {
                        auto it = std::ranges::upper_bound(values, value);
                        if (it == values.end()) return;
                        target = *it;
                    } else {
                        auto it = std::ranges::lower_bound(values, value);
                        if (it == values.begin()) return;
                        target = *--it;
                    }
                } else if (hi > lo)
                    target = std::clamp(value + sign * def.value("stepValue", 1.), lo, hi);
                Json body = {{"value", target}};
                if (def.value("hasAuto", false)) body["auto"] = false;
                if (def.value("dataType", "") == "zone" || def.value("dataType", "") == "sector") {
                    for (auto field : {"endValue", "startDistance", "endDistance", "enabled"})
                        if (v.contains(field)) body[field] = v.at(field);
                }
                command({key, body});
            },
            known && s.writable(key), key != "range" && known && hi > lo ? (value - lo) / (hi - lo) : -1);
    };
    if (d.sheet == Sheet::measure) {
        text("Bearing and range", row(0));
        button(d.orientation == Orientation::head    ? "Head up · relative"
               : d.orientation == Orientation::north ? "North up · true"
                                                     : "Course up · true",
               row(1), [&d] { d.orientation = Orientation((int(d.orientation) + 1) % 3); });
        button(d.rings ? "Range rings · On" : "Range rings · Off", row(2), [&d] { d.rings = !d.rings; }, d.rings);
        stepper(row(3), "EBL " + format(d.ebl) + (d.orientation == Orientation::head || !d.north ? "°R" : "°T"),
                [&d](int sign) {
                    d.ebl = std::fmod(d.ebl + 360 + sign * 5, 360.f);
                    d.markers = true;
                });
        stepper(row(4), "VRM " + format(d.vrm * s.range / 1852, 2) + " NM", [&d](int sign) {
            d.vrm = std::clamp(d.vrm + sign * .05f, .05f, 1.f);
            d.markers = true;
        });
        button("Markers", row(5, 0, 2), [&d] { d.markers = !d.markers; }, d.markers);
        button("Done", row(5, 1, 2), close);
        return;
    }
    if (d.sheet == Sheet::targets) {
        button("Traffic · AIS + radar", row(0), [this] { openTraffic(); });
        if (!s.alarms.empty()) text(s.alarms.begin().value().value("message", "Radar alert"), row(6));
        if (!d.tracks.empty()) {
            const auto& selection = trafficLayer.contacts.selected;
            auto found = std::ranges::find_if(d.tracks, [&](const auto& r) { return selection == r->id; });
            if (found != d.tracks.end()) d.targetIndex = found - d.tracks.begin();
            d.targetIndex %= d.tracks.size();
            const auto& r = *d.tracks[d.targetIndex];
            button(r.id.label() + " · " + std::string(traffic::label(r.state)) + "  >", row(1),
                   [this, &d] {
                       if (d.tracks.empty()) return;
                       d.targetIndex = (d.targetIndex + 1) % d.tracks.size();
                       trafficLayer.contacts.selected = d.tracks[d.targetIndex]->id;
                       nextTraffic = {};
                   });
            text(traffic::providerSummary(r), row(2));
            Intent stop{r.id.track, {}, Intent::cancel};
            button("Cancel tracking", row(3), [=] { command(stop); }, false, radar::allowed(s, stop));
        } else text(s.targetsSupported ? "No tracks" : "Tracking unavailable", row(1));
        Intent acquire{
            "", {{"bearing", d.ebl * radians_per_degree}, {"distance", d.vrm * s.range}}, Intent::acquire};
        button(
            "Acquire at EBL / VRM", row(4), [=] { command(acquire); }, false,
            d.markers && d.north && d.orientation != Orientation::head && radar::allowed(s, acquire));
        button(d.ack ? "Seen locally" : "Ack locally", row(5, 0, 2), [&d] { d.ack = true; });
        button("Back", row(5, 1, 2), close);
        return;
    }
    if (d.sheet == Sheet::zone) {
        auto &draft = d.zoneDraft;
        auto &body = draft.body;
        auto def = s.definitions.value(draft.key, Json::object());
        text(def.value("name", draft.key), row(0));
        auto field = [&](int i, std::string key, std::string name, bool angle) {
            double unit = angle ? radians_per_degree : 1.;
            double low = angle ? def.value("minValue", 0.) : 0.;
            double high = angle ? def.value("maxValue", 0.) : def.value("maxDistance", 0.);
            const double step = angle ? 5 * unit : 25;
            stepper(
                row(i), name + format(body.value(key, 0.) / unit) + (angle ? "°" : " m"),
                [=, &body](int sign) { body[key] = std::clamp(body.value(key, 0.) + sign * step, low, high); },
                high > low && s.writable(draft.key));
        };
        field(1, "value", "Start ", true);
        field(2, "endValue", "End ", true);
        if (body.contains("startDistance")) {
            field(3, "startDistance", "Inner ", false);
            field(4, "endDistance", "Outer ", false);
        }
        button(
            body.value("enabled", false) ? "Enabled" : "Disabled", row(5),
            [&body] { body["enabled"] = !body.value("enabled", false); }, body.value("enabled", false));
        button("Cancel", row(6, 0, 2), [=] { choose(Sheet::tune); });
        button("Review", row(6, 1, 2), [&d, command] { command(d.zoneDraft); }, false, radar::allowed(s, draft));
        return;
    }
    if (d.sheet == Sheet::tune) {
        button(
            s.authorized ? "Lock controls" : "Enable commands", row(0),
            [&d] { d.client.authorize(!d.data.authorized); }, s.authorized,
            s.online && !s.source.replay && !s.demo);
        if (!s.definitions.empty()) {
            d.controlIndex %= s.definitions.size();
            auto it = std::next(s.definitions.begin(), d.controlIndex);
            auto key = it.key();
            auto &def = it.value();
            stepper(row(1), def.value("name", key), [&d](int sign) {
                d.controlIndex = (d.controlIndex + d.data.definitions.size() + sign) % d.data.definitions.size();
            });
            auto v = s.values.value(key, Json::object());
            auto type = def.value("dataType", "");
            if (type == "zone" || type == "sector") {
                text(v.value("enabled", false) ? "Enabled" : "Disabled", row(2));
                button(
                    "Edit sector…", row(3),
                    [&d, key, v, type] {
                        Json body = {{"value", v.value("value", 0.)},
                                     {"endValue", v.value("endValue", 0.)},
                                     {"enabled", v.value("enabled", false)}};
                        if (type == "zone") {
                            body["startDistance"] = v.value("startDistance", 0.);
                            body["endDistance"] = v.value("endDistance", 0.);
                        }
                        d.zoneDraft = {key, std::move(body)};
                        d.sheet = Sheet::zone;
                    },
                    false, s.writable(key) && v.at("value").is_number() && def.value("units", "rad") == "rad");
            } else {
                control(key, row(2), "");
                if (def.value("hasAuto", false) && v.contains("value"))
                    button(
                        "Toggle automatic", row(3),
                        [=] { command({key, {{"value", v.at("value")}, {"auto", !v.value("auto", false)}}}); },
                        false, s.writable(key));
                else
                    text(s.writable(key) ? "Manual" : "Read only", row(3));
            }
        }
        for (int n = 1; n <= 2; ++n) {
            Intent power{"power", {{"value", n}}};
            button(
                n == 1 ? "Standby…" : "Transmit…", row(4, n - 1, 2), [=] { command(power); }, false,
                radar::allowed(s, power));
        }
        button("Targets", row(5, 0, 2), [=] { choose(Sheet::targets); });
        button("Back", row(5, 1, 2), close);
        return;
    }
    button("Source", row(0, 0, 3), [=] { choose(Sheet::source); });
    button("Tune", row(0, 1, 3), [=] { choose(Sheet::tune); });
    button(
        "Targets", row(0, 2, 3), [=] { choose(Sheet::targets); },
        !d.ack && (!s.alarms.empty() ||
                   std::ranges::any_of(s.targets, [](auto &t) { return t.value("status", "") == "tracking"; })));
    control("range", row(1), "Set  ");
    if (d.view == ViewMode::overlay)
        stepper(
            row(2), "Opacity  " + format(d.opacity * 100) + "%",
            [&d](int sign) {
                d.opacity = std::clamp(d.opacity + .05f * sign, 0.f, 1.f);
                d.save();
            },
            true, d.opacity);
    else
        control("rain", row(2), "Rain  ");
    control("gain", row(3), "Gain  ");
    control("sea", row(4), "Sea  ");
    int last = std::min(7, int(side.height / 48) - 1);
    if (last >= 6 && (s.definitions.contains("doppler") || s.demo))
        button(
            s.demo ? "Doppler · On" : "Doppler · " + reading(s, "doppler"), row(5),
            [&d] {
                d.controlIndex = std::distance(d.data.definitions.begin(), d.data.definitions.find("doppler"));
                d.sheet = Sheet::tune;
            },
            false, !s.demo);
    if (last >= 7 && d.view == ViewMode::split && vulkan) {
        button("Overlay: " + (d.splitChannel.empty() ? std::string("Off") : d.splitChannel), row(6), [&d] {
            auto &map = d.data.radars;
            auto it = map.find(d.splitChannel);
            if (it == map.end())
                it = map.begin();
            else
                ++it;
            d.splitChannel = it == map.end() ? "" : it.key();
            d.save();
        });
    } else if (last >= 7)
        text(s.authorized ? "Commands enabled" : s.command.empty() ? "Read only" : s.command, row(6));
    button("EBL / VRM", row(last, 0, 2), [=] { choose(Sheet::measure); });
    button(
        d.showControls ? "Done"
        : d.rings      ? "Rings on"
                       : "Rings off",
        row(last, 1, 2),
        [&d, close] {
            if (d.showControls)
                close();
            else {
                d.rings = !d.rings;
                d.save();
            }
        },
        d.rings && !d.showControls);
}
} // namespace helm
