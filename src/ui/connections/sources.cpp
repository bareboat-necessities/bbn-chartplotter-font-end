/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#include "instruments.hpp"
#include <uwd/controls/form.hpp>
#include <uwd/controls/text_input.hpp>
#include <uwd/controls/keyboard.hpp>
#include <charconv>
#include <cmath>

namespace helm {
using namespace boat;
namespace {
constexpr auto depthKey = Q::DepthTransducerM;
std::optional<int> correction(const ConnectionEditor& e) {
    if (!e.reference) return 0;
    double metres{};
    auto end = e.distance.data() + e.distance.size();
    auto result = std::from_chars(e.distance.data(), end, metres, std::chars_format::fixed);
    if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(metres) || metres < 0.01 ||
        metres > 10 || std::abs(metres * 100 - std::round(metres * 100)) > 1e-6)
        return {};
    return int(std::round(metres * 100)) * e.reference;
}
bool current(const Snapshot* s, signalk_mini::ReceiverId sensor) {
    if (!s || s->mode != vessel::Mode::live) return false;
    auto& depth = s->data[depthKey];
    return depth.valid && depth.receiver() == sensor &&
           std::chrono::microseconds(depth.age_us(s->data.now_us)) + (Clock::now() - s->captured) <= lifetime;
}
void diagram(Painter& p, Rect b, const Theme& t, int reference) {
    float left = b.x + 14, top = b.y + 14;
    float x = left + 70, water = top + 9, sensor = top + 34, keel = top + 57;
    p.line({left, water}, {x + 93, water}, 2, t.blue);
    p.line({left + 10, top}, {x + 45, top}, 3, t.text);
    p.line({left + 10, top}, {left + 25, sensor}, 3, t.text);
    p.line({left + 25, sensor}, {x + 20, sensor}, 3, t.text);
    p.line({x + 20, sensor}, {x + 45, top}, 3, t.text);
    p.line({x - 20, sensor}, {x - 13, keel}, 4, t.text);
    p.line({x - 13, keel}, {x - 4, keel}, 4, t.text);
    p.line({x - 4, keel}, {x - 4, sensor}, 4, t.text);
    p.disc({x + 10, sensor}, 5, t.amber);
    float y = reference < 0 ? keel : reference > 0 ? water : sensor;
    p.line({x + 35, y}, {x + 86, y}, 2, t.amber);
    p.line({x + 60, y}, {x + 60, b.bottom() - 8}, 2, t.amber);
    p.line({x + 54, b.bottom() - 15}, {x + 60, b.bottom() - 8}, 2, t.amber);
    p.line({x + 66, b.bottom() - 15}, {x + 60, b.bottom() - 8}, 2, t.amber);
    p.text(label(reference < 0   ? "Below keel"
                 : reference > 0 ? "Below surface"
                                 : "Transducer",
                 p.language()),
           {x + 101, y}, 16, t.amber, Align::left, true, b.width - 193);
    p.line({left, b.bottom() - 5}, {b.right() - 12, b.bottom() - 5}, 2, t.muted);
}
} // namespace

void Helm::addSources() {
    auto& e = editor;
    bool depth = e.page == Tab::depth;
    auto body = area.body;
    action(ui, "Cancel", [this] { connectionBack(); }).set_bounds({10, body.y + 5, 90, 48});
    ui.add<Illustration>([&e, depth](Painter& p, Rect b, const Theme& t) {
          line(p, b, t, label(depth ? "Depth reference" : instruments[size_t(e.device)].title, p.language()),
               e.message.empty() ? label(depth ? "Depth sounder" : "Preferred source", p.language())
                                 : label(e.message, p.language()),
               !e.message.empty());
      }).set_bounds({105, body.y, body.width - 115, 58});
    ui.set_insets({10, body.y + 60, 10, 6});
    auto& form = ui.add<Form>();
    e.list = &form;
    form.set_gap(5);
    form.set_padding(1);
    if (depth) {
        info(form, [&e](Painter& p, Rect b, const Theme& t) { diagram(p, b, t, e.reference); }, 100);
        auto& refs = form.add<Row>();
        refs.set_padding(0);
        for (int ref : {0, -1, 1})
            action(
                refs,
                !ref      ? "Transducer"
                : ref < 0 ? "Below keel"
                          : "Below surface",
                [&e, ref] {
                    e.reference = ref;
                    e.changed = true;
                },
                e.reference == ref ? Style::primary : Style::plain);
        if (e.reference) {
            auto& value = form.add_field<TextInput>(
                label(e.reference < 0 ? "Sensor above keel (m)" : "Sensor below surface (m)", ui.language()),
                e.distance, InputKind::number);
            value.set_max_length(6);
            value.on_change = [&e, this](std::string_view text) {
                e.distance = text;
                e.message.clear();
                ui.invalidate();
            };
            form.set_validator(value, [&e]() -> Label {
                return correction(e) ? "" : label("Enter 0.01 to 10.00 m", language());
            });
        }
        info(form, [this, &e](Painter& p, Rect b, const Theme& t) {
            auto s = model.readings;
            if (!current(s.get(), e.transducer))
                return line(p, b, t, label("Preview paused", p.language()),
                            label("Depth expired or receiver changed", p.language()), true);
            auto cm = correction(e);
            if (!cm)
                return line(p, b, t, label("Enter a positive distance", p.language()),
                            label("Choose Transducer for zero correction", p.language()), true);
            auto raw = *s->value(depthKey);
            line(p, b, t,
                 "Raw " + number(raw, "%.2f m") + (*cm < 0 ? " - " : " + ") +
                     number(std::abs(*cm) / 100., "%.2f m") + " = " + number(raw + *cm / 100., "%.2f m"),
                 "Preview · " + sourceName(sensors, *s, e.transducer.source, e.transducer.peer));
        });
        action(
            form, "Review correction",
            [this, &e, &form] {
                if (!form.validate()) return;
                e.pending = sensors;
                if (!current(model.readings.get(), e.transducer) ||
                    !e.pending.calibrate(e.transducer, *correction(e), *model.readings)) {
                    e.message = "Check transducer or existing calibration";
                    ui.invalidate();
                    return;
                }
                e.activating = e.calibrating = true;
                reviewConnections();
            },
            Style::primary);
        ui.add<Keyboard>();
        return;
    }

    const bool wide = body.width >= 700;
    const auto d = e.device;
    const float width = wide ? body.width * .47f : body.width - 20;
    const Rect choices{10, body.y + 62, width, body.height - 128};
    form.set_bounds(choices);
    auto& details = wide ? ui.add<ScrollView>() : static_cast<ScrollView&>(form);
    if (wide) {
        details.set_padding(1);
        details.set_gap(5);
        details.set_bounds({choices.right() + 12, choices.y, body.width - width - 32, body.height - 70});
    }
    // Keep stable slots while the link state and the active receiver change.
    auto choice = [this, &e, &form, d](unsigned source, std::string title) {
        auto& row = form.add<HelmButton>(
            title,
            [this, &e, d, source, title](Painter& p, Rect b, const Theme& t) {
                bool selected = e.proposal == source;
                bool valid = !source || eligible(model, d, source);
                bool active = source && model.readings && std::ranges::any_of(fields, [&](Field f) {
                                  if (f.device() != d || !f.installed(model.equipment)) return false;
                                  const auto& m = model.readings->data[f.key];
                                  return m.valid && matchesSource(source, m.source);
                              });
                p.box(b.inset(1), 8, selected ? t.face : t.panel, selected ? t.blue : t.border, 1);
                auto center = middle(b);
                p.ring({b.x + 19, center.y}, 9, 2, valid ? t.blue : t.muted);
                if (selected) p.disc({b.x + 19, center.y}, 5, t.blue);
                b.x += 24;
                b.width -= 24;
                line(p, b, t, title,
                     label(!source  ? "Use receiver priorities"
                           : active ? "In use now"
                           : valid  ? "Valid alternative"
                                    : "No eligible reading",
                           p.language()),
                     selected && !valid);
            },
            [this, &e, d, source, &form] {
                e.message.clear();
                if (source && !eligible(model, d, source))
                    e.message = "No eligible reading";
                else
                    e.proposal = source;
                e.offset = form.offset();
                e.changed = true;
            });
        form.set_size(row, 58);
    };
    choice(0, label("Automatic", ui.language()));
    for (size_t i = 0; i < sensors.inputs.size() + 2; ++i) {
        if (!sensors.supports(i, d)) continue;
        bool enabled = !i       ? (gpsEndpoint.empty() ? sensors.gpsd : gpsEndpoint) != "off"
                       : i == 1 ? sensors.remoteEnabled
                                : sensors.inputs[i - 2].enabled;
        if (enabled || sensors.preferred[d] == id(sensors, i)) choice(id(sensors, i), name(sensors, i));
    }
    action(form, "+ Add device", [&e] { e.visit(Tab::add); });
    auto& review = action(
        ui, "Review preference",
        [this, &e, d] {
            e.pending = sensors;
            if (e.proposal) {
                if (!eligible(model, d, e.proposal) || !e.pending.prefer(e.proposal, d, *model.readings)) {
                    e.message = "No eligible reading";
                    ui.invalidate();
                    return;
                }
                for (size_t i = 0; i < sensors.inputs.size() + 2; ++i)
                    if (id(sensors, i) == e.proposal) e.index = i;
            } else {
                e.pending.preferred.ids[size_t(d)] = 0;
            }
            e.activating = e.preferring = true;
            reviewConnections();
        },
        Style::primary);
    review.set_bounds({10, body.bottom() - 58, width, 50});
    review.set_enabled(e.proposal != sensors.preferred[d]);
    auto& buttons = details.add<Row>();
    details.set_size(buttons, 50);
    buttons.set_padding(0);
    action(buttons, "Check receiver", [this, &e, d] {
        auto r = summary(d, sensors, model, Clock::now(), aisCount(trafficLayer.contacts));
        if (r.receiver) e.index = *r.receiver;
        e.visit(r.receiver ? Tab::check : Tab::devices);
    });
    if (d == Device::gnss)
        action(buttons, "Antenna position", [&e] { e.visit(Tab::antennas); });
    if (d == Device::depth && std::ranges::any_of(sensors.inputs, [](const Entry& entry) {
            auto protocol = entry.input.protocol;
            return entry.enabled && (protocol == Protocol::nmea0183 || protocol == Protocol::seatalk);
        }))
        action(buttons, "Depth reference", [this, &e] {
            auto s = model.readings;
            if (!s || !s->value(depthKey)) {
                e.message = "No valid reading";
                ui.invalidate();
                return;
            }
            auto rx = s->data[depthKey].receiver();
            for (size_t i = 2; i < sensors.inputs.size() + 2; ++i) {
                if (id(sensors, i) != rx.source) continue;
                e.index = i;
                e.transducer = rx;
                int cm = s->depthOffsetCm();
                e.reference = (cm > 0) - (cm < 0);
                e.distance = cm ? number(std::abs(cm) / 100., "%.2f") : "";
                e.visit(Tab::depth);
                return;
            }
            e.message = "Local depth required";
            ui.invalidate();
        });
    for (auto f : fields) {
        if (f.device() != d || !f.installed(model.equipment)) continue;
        info(
            details,
            [this, &e, f](Painter& p, Rect b, const Theme& t) {
                auto r = reading(f, sensors, model.readings.get(), e.now, aisCount(trafficLayer.contacts));
                line(p, b, t, label(r.label, p.language()) + " · " + label(r.value, p.language()),
                     r.description(), !r.available);
            },
            52);
    }
    form.scroll_to(e.offset);
}
} // namespace helm
