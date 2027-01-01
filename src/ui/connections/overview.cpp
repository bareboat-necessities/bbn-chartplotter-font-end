/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#include "instruments.hpp"

namespace helm {
using namespace boat;
namespace {
double elapsed(const Snapshot& s, Clock::time_point now) {
    return s.mode == vessel::Mode::live
               ? std::max(0., std::chrono::duration<double>(now - s.captured).count())
               : 0;
}
double age(const Snapshot& s, uint64_t tick, Clock::time_point now) {
    return (s.data.now_us - std::min(tick, s.data.now_us)) / 1e6 + elapsed(s, now);
}
std::string condition(const Preferences& p, size_t i, const Snapshot* s, Clock::time_point now) {
    if (!i && p.gpsd == "off" && (!s || s->gpsStatus == Status::disabled || s->mode != vessel::Mode::live))
        return "Disabled";
    if (i >= 2 && !p.inputs[i - 2].enabled) return "Disabled";
    if (i == 1 && !Service::signalKSupported()) return "Setup only";
    if (i == 1 && !p.remoteEnabled) return "Disabled";
    if (!s || s->mode != vessel::Mode::live) return "Offline";
    auto h = s->health(id(p, i));
    if (!i) {
        switch (s->gpsStatus) {
        case Status::disabled:
            return "Disabled";
        case Status::ambiguous:
            return "Multiple GPS sources";
        case Status::noFix:
            return "No GPS fix";
        case Status::stale:
            return "Expired fix";
        default:
            break;
        }
    }
    if (!h || !h->connected) return h && h->errors ? "Disconnected · retrying" : "Connecting";
    if (i == 1) return "Streaming";
    if (h->scanning) return "Scanning baud rates";
    if (!h->lastInputUs || age(*s, h->lastInputUs, now) > 5) return "Open · silent";
    if (!h->lastAcceptedUs || age(*s, h->lastAcceptedUs, now) > 5) return "Bytes · no accepted data";
    return "Receiving";
}
std::string advice(std::string_view status, bool ais) {
    if (status == "Disabled" || status == "Setup only") return "Review the saved input settings.";
    if (status == "Offline") return "Live hardware is off in this session.";
    if (status == "Multiple GPS sources") return "Choose a GPSD host or pin its device.";
    if (status == "No GPS fix") return "Check the antenna and view of the sky.";
    if (status == "Scanning baud rates") return "Waiting for a valid message";
    if (status.starts_with("Bytes")) return "Check data format, filtering and baud.";
    if (status == "Receiving" || status == "Streaming") return "Only valid readings can be selected.";
    if (ais && status.starts_with("Open")) return "AIS may be quiet. Check sender and port.";
    return "Check power and the cable or network.";
}
} // namespace

Reading boat::reading(Field item, const Preferences& p, const Snapshot* s, Clock::time_point now,
                      size_t targets) {
    Reading r{item.label, "No data", "No receiver", "Add device"};
    auto q = item.key;
    if (!s) return r;
    if (q == Q::DepthTransducerM)
        r.label = s->depthOffsetCm() < 0   ? "Depth below keel"
                  : s->depthOffsetCm() > 0 ? "Depth below surface"
                                           : "Depth at transducer";
    if (q != Q::Count) {
        const auto heading = q == Q::HeadingTrueDeg ? s->heading() : Heading{};
        r.derived = heading.derived;
        auto& m = s->data[r.derived ? Q::HeadingMagneticDeg : q];
        double seconds = age(*s, m.received_us, now);
        if (r.derived) {
            seconds = std::max(seconds, age(*s, s->data[Q::Position].received_us, now));
            r.label = "True heading (derived)";
            r.detail = "GNSS + WMM2025 · " + number(*heading.variationEast, "%+.1f°");
        }
        if (m.valid && (s->mode != vessel::Mode::live || seconds < 5)) {
            r.available = true;
            r.source = sourceName(p, *s, m.source, m.peer);
            r.age = number(seconds) + " s ago";
            if (q == Q::Position)
                r.value = "Valid fix";
            else if (q == Q::DepthTransducerM)
                r.value = number(*s->depth(), item.format);
            else
                r.value = number(heading.trueDegrees.value_or(m.value), item.format);
            if (s->mode == vessel::Mode::live)
                for (size_t i = 0; i < p.inputs.size() + 2; ++i)
                    if (matchesSource(id(p, i), m.source)) r.receiver = i;
            return r;
        }
    }
    if (s->mode == vessel::Mode::replay) {
        r.source = "Voyage replay";
        r.age = "Recorded";
        if (q == Q::Count && targets) {
            r.value = std::to_string(targets) + " targets";
            r.available = true;
        }
        return r;
    }
    // Retain the last source on loss. A valid reading always takes precedence.
    int best = 0;
    for (size_t i = 0; i < p.inputs.size() + 2; ++i) {
        if (!p.supports(i, item.device())) continue;
        auto h = s->health(id(p, i));
        // A generic network input may carry many instruments, or just one.
        // Never attribute a missing measurement to it on protocol alone.
        int rank = 0;
        if (item.device() == Device::gnss &&
            (!i || (i >= 2 && p.inputs[i - 2].input.protocol == Protocol::ubx)))
            rank = h ? 2 : 1;
        if (p.preferred[item.device()] == id(p, i)) rank = 3;
        if (q != Q::Count && matchesSource(id(p, i), s->data[q].source)) rank = 4;
        if (q == Q::Count && i >= 1) {
            if (i >= 2 && p.inputs[i - 2].input.protocol == Protocol::ais) rank = h ? 3 : 1;
            if (h && h->lastAisUs) rank = 4;
            if (h && h->connected && h->lastAisUs && age(*s, h->lastAisUs, now) <= 5) rank = 6;
        }
        if (rank <= best) continue;
        best = rank;
        r.receiver = i;
        r.source = name(p, i);
        r.age = "Check receiver";
        if (rank == 6) {
            r.source += peerName(h->aisPeer);
            r.available = true;
            r.value = targets ? std::to_string(targets) + " total" : "No targets";
            r.age = number(age(*s, h->lastAisUs, now)) + " s ago";
        }
    }
    if (q == Q::Position && s->gpsStatus == Status::noFix) r.value = "No fix";
    if (q != Q::Count && s->data[q].revision) r.value = "Expired";
    return r;
}
Reading boat::summary(Device d, const Preferences& prefs, const State& state, Clock::time_point now,
                      size_t targets) {
    if (d == Device::autopilot) return {"Autopilot", "Demo only", "No steering output", ""};
    Reading result;
    bool mixed = false;
    for (auto item : fields) {
        if (item.device() != d || !item.installed(state.equipment)) continue;
        auto r = reading(item, prefs, state.readings.get(), now, targets);
        if (result.label.empty() || (r.available && !result.available)) result = r;
        if (r.available && result.source != r.source) mixed = true;
        // Standalone motion cannot establish a fix.
        if (item.key == Q::Position && !r.available) break;
    }
    result.mixed = mixed;
    if (mixed) result.source = "Multiple sources";
    if (result.available && d == Device::depth) result.source += " · " + label(result.label, language());
    return result;
}

void Helm::addOverview() {
    auto& e = editor;
    e.now = Clock::now();
    auto frame = area.body;
    bool wide = frame.width >= 700;
    bool home = e.page == Tab::instruments;
    bool devices = e.page == Tab::devices;
    bool split = devices && wide;
    bool stats = e.page == Tab::details;
    auto edit = [this, &e](size_t i) {
        e.index = i;
        e.draft = sensors;
        e.begin(i);
    };
    auto add = [&e] {
        e.visit(Tab::add, e.focus);
        e.device = Device::none;
    };
    float right = frame.right() - 10;
    auto tool = [&](std::string label, float width, auto fn, Style style = Style::plain) {
        right -= width;
        action(ui, label, fn, style).set_bounds({right, frame.y + 5, width, 48});
        right -= 8;
    };
    if ((home || devices) && !model.replay)
        tool(wide ? "+ Add device" : "+ Add", wide ? 168 : 86, add, Style::primary);
    if (home && !model.replay)
        tool("Connections", wide ? 158 : 114, [&e] {
            e.device = Device::none;
            e.visit(Tab::devices);
        });
    std::string title = home      ? "Boat data"
                        : devices ? "Connections"
                        : stats   ? "Details"
                                  : name(sensors, e.index);
    if (home || devices || stats) title = label(title, ui.language());
    ui.add<HelmButton>(
          "Back",
          [title](Painter& p, Rect b, const Theme& t) {
              auto y = middle(b).y;
              p.line({15, y}, {35, y}, 2, t.text);
              p.line({15, y}, {23, y - 8}, 2, t.text);
              p.line({15, y}, {23, y + 8}, 2, t.text);
              p.text(title, {45, y}, 21, t.text, Align::left, true, b.width - 49);
          },
          [this] { connectionBack(); })
        .set_bounds({0, frame.y + 4, right, 50});
    Rect body{10, frame.y + 62, frame.width - 20, frame.height - 70};
    auto column = [this](Rect box) -> ScrollView& {
        auto& list = ui.add<ScrollView>();
        list.set_gap(2);
        list.set_padding(0);
        list.set_bounds(box);
        return list;
    };
    auto get = [this, &e](Field item) {
        return reading(item, sensors, model.readings.get(), e.now, aisCount(trafficLayer.contacts));
    };
    if (home || devices) {
        auto box = body;
        if (split) box.width *= .39f;
        auto& list = column(box);
        e.list = &list;
        Widget* focus = nullptr;
        if (configError) note(list, "Invalid profile", "A manual save will replace it.");
        if (home) {
            const auto count = std::ranges::count_if(
                instruments, [this](auto item) { return installed(item.device, model.equipment); });
            const float height = std::clamp((box.height + 2) / count - 2, 48.f, 90.f);
            for (auto item : instruments) {
                auto d = item.device;
                if (!installed(d, model.equipment)) continue;
                auto show = [this, &e, d] {
                    return summary(d, sensors, model, e.now, aisCount(trafficLayer.contacts));
                };
                auto title = label(item.title, ui.language());
                auto& row = list.add<HelmButton>(
                    title,
                    [show, item, title, wide](Painter& p, Rect b, const Theme& t) {
                        auto r = show();
                        auto y = middle(b).y;
                        bool pilot = item.device == Device::autopilot;
                        auto ink = r.available ? t.blue : r.receiver ? t.amber : t.muted;
                        p.box(b, 7, r.available ? t.panel : t.face);
                        float x = b.x + (wide ? 54 : 40);
                        p.icon(item.icon, {b.x + (wide ? 13 : 6.f), y - 14, 28, 28}, ink);
                        float end = b.right() - 30;
                        float sourceX = wide ? b.x + b.width * .35f : x;
                        float valueX = end - (wide ? b.width * .16f : 0);
                        float split = wide ? b.x + b.width * .64f : end - 96;
                        p.text(title, {x, y - (wide ? 0 : 12.f)}, wide ? 18 : 16, t.text, Align::left, true,
                               (wide ? sourceX : split) - x - 5);
                        p.text(pilot || r.mixed || !r.receiver ? label(r.source, p.language()) : r.source,
                               {sourceX, y + (wide ? 0 : 12.f)}, 15, t.muted, Align::left, false,
                               split - sourceX - 5);
                        p.text(label(r.value, p.language()), {valueX, y - (wide ? 0 : 12.f)}, wide ? 19 : 16,
                               r.available ? t.text : ink, Align::right, true, valueX - split);
                        p.text(label(r.age, p.language()), {end, y + (wide ? 0 : 12.f)}, wide ? 15 : 14,
                               r.available ? t.muted : ink, Align::right, false,
                               wide ? end - valueX - 8 : end - split);
                        p.line({b.right() - 20, y - 6}, {b.right() - 14, y}, 2, t.muted);
                        p.line({b.right() - 20, y + 6}, {b.right() - 14, y}, 2, t.muted);
                    },
                    [this, &e, d, show] {
                        if (model.replay) return open(Panel::playback);
                        if (d == Device::autopilot) return open(Panel::pilot);
                        auto r = show();
                        e.device = d;
                        e.index = r.receiver.value_or(0);
                        e.proposal = sensors.preferred[d];
                        e.preferring = e.calibrating = e.removing = false;
                        if (d == Device::ais)
                            e.visit(r.receiver ? Tab::check : Tab::add, int(d));
                        else
                            e.visit(Tab::sources, int(d));
                    });
                list.set_size(row, height);
                if (e.focus == int(d)) focus = &row;
            }
        } else {
            for (size_t i = 0; i < sensors.inputs.size() + 2; ++i) {
                if (i == 1 && sensors.remote.empty()) continue;
                auto title = name(sensors, i);
                auto& row = list.add<HelmButton>(
                    title,
                    [this, &e, i, title, split](Painter& p, Rect b, const Theme& t) {
                        bool selected = split && e.index == i;
                        p.box(b.inset(1), 8, selected ? t.face : t.panel, selected ? t.blue : t.border, 1);
                        line(p, b, t, title,
                             label(condition(sensors, i, model.readings.get(), e.now), p.language()));
                    },
                    [&e, i, split] {
                        e.index = i;
                        if (split) {
                            e.offset = e.list->offset();
                            e.focus = int(i);
                            e.changed = true;
                        } else
                            e.visit(Tab::check, int(i));
                    });
                list.set_size(row, 78);
                if (e.focus == int(i)) focus = &row;
            }
        }
        list.scroll_to(e.offset);
        if (focus) ui.focus(focus);
        if (!split) return;
        body.x = box.right() + 10;
        body.width -= box.width + 10;
    }
    auto& detail = column(body);
    auto i = e.index;
    auto source = id(sensors, i);
    bool ais = i >= 2 && sensors.inputs[i - 2].input.protocol == Protocol::ais;
    if (!stats) {
        auto& buttons = detail.add<Row>();
        buttons.set_padding(0);
        detail.set_size(buttons, 50);
        action(buttons, "View details", [&e] { e.visit(Tab::details, e.focus); });
        action(buttons, "Menu", [&e] { e.visit(Tab::menu, e.focus); });
        action(buttons, "Edit", [edit, i] { edit(i); }, Style::primary);
        if (sensors.supports(i, Device::gnss))
            action(detail, "Antenna position", [&e] { e.visit(Tab::antennas); });
    }
    info(detail, [this, i, ais, &e](Painter& p, Rect b, const Theme& t) {
        auto status = condition(sensors, i, model.readings.get(), e.now);
        if (ais && status == "Receiving" && !aisCount(trafficLayer.contacts)) {
            line(p, b, t, label("No targets", p.language()), "Valid AIS messages are arriving.");
            return;
        }
        line(p, b, t, label(status, p.language()), label(advice(status, ais), p.language()),
             status != "Receiving" && status != "Streaming");
    });
    note(detail, name(sensors, i), endpoint(sensors, i));
    if (i >= 2 && sensors.inputs[i - 2].input.transport == Transport::serial)
        info(detail, [this, source](Painter& p, Rect b, const Theme& t) {
            auto h = model.readings ? model.readings->health(source) : nullptr;
            auto rate = h && h->baud ? std::to_string(h->baud) : label("No data", p.language());
            line(p, b, t, label("Baud rate", p.language()) + " · " + rate,
                 h && h->scanning ? label("Scanning baud rates", p.language()) : "");
        });
    if (!i)
        info(detail, [this](Painter& p, Rect b, const Theme& t) {
            auto s = model.readings;
            if (s && liveSession && !s->endpoint.empty())
                line(p, b, t, "GPSD · " + deviceName(s->endpoint), deviceName(s->device));
            else
                line(p, b, t, "GPSD", sensors.device.empty() ? "No device pin" : deviceName(sensors.device));
        });
    if (!i && (!gpsEndpoint.empty() || !gpsDevice.empty()))
        note(detail, "GPSD environment override", "Check BBN_GPSD and BBN_GPSD_DEVICE.");
    if (stats) {
        info(detail, [this, source, &e](Painter& p, Rect b, const Theme& t) {
            auto s = model.readings;
            auto h = s ? s->health(source) : nullptr;
            if (source == 200 && h) {
                line(p, b, t, "ID 200 · " + std::to_string(h->errors) + " errors",
                     "Byte and message counts unavailable");
                return;
            }
            auto seconds = h ? age(*s, h->startedUs, e.now) : 0.;
            line(p, b, t,
                 "ID " + std::to_string(source) + (h ? " · " + std::to_string(h->bytes) + " bytes" : ""),
                 h ? std::to_string(h->messages) + " accepted · " +
                         number(seconds > 0 ? h->messages / seconds : 0) + "/s · " +
                         std::to_string(h->errors) + " errors"
                   : "No live counters");
        });
        info(detail, [this](Painter& p, Rect b, const Theme& t) {
            line(p, b, t, label("Recent events", p.language()),
                 std::to_string(receiverEvents.omitted) + " older events omitted");
        });
        for (int n = 0; n < 12; ++n)
            info(
                detail,
                [this, source, n](Painter& p, Rect b, const Theme& t) {
                    int k = 0;
                    for (auto it = receiverEvents.recent.rbegin(); it != receiverEvents.recent.rend(); ++it) {
                        if (!matchesSource(source, it->source) || k++ != n) continue;
                        constexpr const char* kinds[]{"Lost", "Selected", "Expired", "Link", "Error", "AIS"};
                        line(p, b, t,
                             "#" + std::to_string(it->sequence) + " · " + kinds[int(it->kind)] +
                                 peerName(it->peer),
                             "");
                        break;
                    }
                },
                48);
        return;
    }
    for (auto item : fields) {
        if (!item.installed(model.equipment) || !sensors.supports(i, item.device())) continue;
        info(detail, [get, i, item](Painter& p, Rect b, const Theme& t) {
            auto r = get(item);
            r.label = label(r.label, p.language());
            r.value = label(r.value, p.language());
            if (r.available && r.receiver == i)
                line(p, b, t, r.label + " · " + r.value, r.description());
            else
                line(p, b, t, r.label, r.available ? "In use · " + r.source : r.value);
        });
    }
}
} // namespace helm
