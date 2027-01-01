#include "boat.hpp"

namespace helm {
using namespace boat;
namespace {
struct Instrument {
    Q key;
    const char* label;
    Icon icon;
    const char* format;
    bool installed(const Equipment& eq) const {
        switch (key) {
        case Q::ApparentWindKn:
        case Q::ApparentWindDeg:
            return eq.windSensor;
        case Q::HeadingTrueDeg:
        case Q::HeadingMagneticDeg:
            return eq.compass;
        case Q::RollDeg:
        case Q::PitchDeg:
            return eq.attitude;
        case Q::SpeedThroughWaterKn:
            return eq.speedThroughWater;
        default:
            return true;
        }
    }
};
constexpr Instrument instruments[]{
    {Q::Position, "GPS position", Icon::sensor_gps_full, ""},
    {Q::SpeedOverGroundKn, "Speed over ground", Icon::speed, "%.1f kn"},
    {Q::CourseTrueDeg, "Course over ground", Icon::heading_n_up_proposal, "%03.0f° T"},
    {Q::DepthTransducerM, "Depth", Icon::depth, "%.1f m"},
    {Q::Count, "AIS traffic", Icon::ais_target_activated_iec, ""},
    {Q::ApparentWindKn, "Apparent wind", Icon::wind, "%.1f kn"},
    {Q::ApparentWindDeg, "Wind angle", Icon::wind, "%.0f°"},
    {Q::HeadingTrueDeg, "True heading", Icon::heading_n_up_proposal, "%03.0f° T"},
    {Q::HeadingMagneticDeg, "Magnetic heading", Icon::heading_n_up_proposal, "%03.0f° M"},
    {Q::SpeedThroughWaterKn, "Speed through water", Icon::speed, "%.1f kn"},
    {Q::RollDeg, "Roll", Icon::own_ship_iec, "%.1f°"},
    {Q::PitchDeg, "Pitch", Icon::own_ship_iec, "%.1f°"},
};
struct Reading {
    std::string label, value, source, age;
    std::optional<size_t> receiver;
    bool available{};
};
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
    if (!h->lastInputUs || age(*s, h->lastInputUs, now) > 5) return "Open · silent";
    if (!h->lastAcceptedUs || age(*s, h->lastAcceptedUs, now) > 5) return "Bytes · no accepted data";
    return "Receiving";
}
std::string advice(std::string_view status, bool ais) {
    if (status == "Disabled" || status == "Setup only") return "Review the saved input settings.";
    if (status == "Offline") return "Live hardware is off in this session.";
    if (status == "Multiple GPS sources") return "Choose a GPSD host or pin its device.";
    if (status == "No GPS fix") return "Check the antenna and view of the sky.";
    if (status.starts_with("Bytes")) return "Check data format, filtering and baud.";
    if (status == "Receiving" || status == "Streaming") return "Only valid readings can be selected.";
    if (ais && status.starts_with("Open")) return "AIS may be quiet. Check sender and port.";
    return "Check power and the cable or network.";
}
bool supports(const Preferences& p, size_t i, Q q) {
    if (i == 1) return !p.remote.empty();
    bool fix = q == Q::Position || q == Q::SpeedOverGroundKn || q == Q::CourseTrueDeg;
    if (!i) return fix;
    switch (p.inputs[i - 2].input.protocol) {
    case Protocol::ais:
        return q == Q::Count;
    case Protocol::ubx:
        return fix;
    case Protocol::seatalk:
        return q != Q::Count && !fix;
    default:
        return true;
    }
}
Reading reading(Instrument item, const Preferences& p, const Snapshot* s, Clock::time_point now,
                size_t targets) {
    Reading r{item.label, "No data", "No receiver", "Add device"};
    auto q = item.key;
    if (!s) return r;
    if (q == Q::DepthTransducerM)
        r.label = s->depthOffsetCm() < 0   ? "Depth below keel"
                  : s->depthOffsetCm() > 0 ? "Depth below surface"
                                           : "Depth at transducer";
    if (q != Q::Count) {
        auto& m = s->data[q];
        double seconds = age(*s, m.received_us, now);
        if (m.valid && (s->mode != vessel::Mode::live || seconds < 5)) {
            r.available = true;
            r.source = sourceName(p, *s, m.source, m.peer);
            r.age = number(seconds) + " s ago";
            r.value = q == Q::Position
                          ? "Valid fix"
                          : number(q == Q::DepthTransducerM ? *s->depth() : m.value, item.format);
            if (s->mode == vessel::Mode::live)
                for (size_t i = 0; i < p.inputs.size() + 2; ++i)
                    if (matches(id(p, i), m.source)) r.receiver = i;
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
        if (!supports(p, i, q)) continue;
        auto h = s->health(id(p, i));
        int rank = h ? 3 : 1;
        if (q != Q::Count && matches(id(p, i), s->data[q].source)) rank = 4;
        if (q == Q::Count && i >= 1) {
            if (i >= 2 && p.inputs[i - 2].input.protocol == Protocol::ais) rank += 2;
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
} // namespace

void Helm::addOverview() {
    auto& e = editor;
    e.now = Clock::now();
    auto frame = area.body;
    bool wide = frame.width >= 700;
    bool home = e.page == Tab::readings;
    bool devices = e.page == Tab::devices;
    bool split = devices && wide;
    bool stats = e.page == Tab::details;
    auto edit = [this, &e](size_t i) {
        e.index = i;
        e.draft = sensors;
        e.begin(i);
    };
    auto add = [&e] { e.visit(Tab::add, e.focus); };
    float right = frame.right() - 10;
    auto tool = [&](std::string label, float width, auto fn, Style style = Style::plain) {
        right -= width;
        action(ui, label, fn, style).set_bounds({right, frame.y + 5, width, 48});
        right -= 8;
    };
    if ((home || devices) && !model.replay)
        tool(wide ? "+ Add device" : "+ Add", wide ? 168 : 86, add, Style::primary);
    if (home && !model.replay) tool("Devices", wide ? 144 : 94, [&e] { e.visit(Tab::devices); });
    std::string title = home ? "Boat data" : devices ? "Devices" : stats ? "Details" : name(sensors, e.index);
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
    auto get = [this, &e](Instrument item) {
        return reading(item, sensors, model.readings.get(), e.now, traffic.records.size());
    };
    if (home || devices) {
        auto box = body;
        if (split) box.width *= .39f;
        auto& list = column(box);
        e.list = &list;
        Widget* focus = nullptr;
        if (configError) note(list, "Invalid profile", "A manual save will replace it.");
        if (home) {
            for (auto item : instruments) {
                if (!item.installed(model.equipment)) continue;
                auto& row = list.add<HelmButton>(
                    label(item.label, ui.language()),
                    [get, item, wide](Painter& p, Rect b, const Theme& t) {
                        auto r = get(item);
                        auto y = middle(b).y;
                        auto ink = r.available ? t.blue : t.amber;
                        p.box(b, 7, r.available ? t.panel : t.face);
                        if (!r.available) p.box({b.x, y - 21, 4, 42}, 2, ink);
                        float x = b.x + (wide ? 62 : 40);
                        float valueX = b.x + b.width * (wide ? .65f : .91f);
                        p.icon(item.icon, {b.x + (wide ? 17 : 7.f), y - 14, 28, 28}, ink);
                        p.text(label(r.label, p.language()), {x, y - 11}, wide ? 19 : 16, t.text, Align::left,
                               true, b.width * .61f - (x - b.x));
                        p.text(r.source, {x, y + 12}, 15, t.muted, Align::left, false,
                               b.width * .61f - (x - b.x));
                        p.text(label(r.value, p.language()), {valueX, y - (wide ? 0 : 11.f)}, wide ? 24 : 17,
                               r.available ? t.text : ink, wide ? Align::center : Align::right, true,
                               b.width * .26f);
                        p.text(label(r.age, p.language()), {b.right() - 31, y + (wide ? 0 : 12.f)},
                               wide ? 16 : 14, r.available ? t.muted : ink, Align::right, false,
                               b.width * (wide ? .20f : .31f));
                        p.line({b.right() - 20, y - 6}, {b.right() - 14, y}, 2, t.muted);
                        p.line({b.right() - 20, y + 6}, {b.right() - 14, y}, 2, t.muted);
                    },
                    [this, &e, item, get, add] {
                        auto r = get(item);
                        if (model.replay) {
                            open(Panel::playback);
                            return;
                        }
                        e.quantity = item.key;
                        if (r.receiver) {
                            e.index = *r.receiver;
                            e.readingLabel = label(r.label, ui.language());
                            e.proposal.reset();
                            e.preferring = e.calibrating = e.removing = false;
                            e.visit(r.available && item.key != Q::Count ? Tab::sources : Tab::check,
                                    int(item.key));
                        } else if (r.available)
                            e.visit(Tab::devices, int(item.key));
                        else
                            add();
                    });
                list.set_size(row, std::clamp((box.height - 8) / 5, 62.f, 102.f));
                if (e.focus == int(item.key)) focus = &row;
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
                        e.quantity = Q::Count;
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
    }
    info(detail, [this, i, ais, &e](Painter& p, Rect b, const Theme& t) {
        auto status = condition(sensors, i, model.readings.get(), e.now);
        if (e.quantity == Q::Count && ais && status == "Receiving" && !traffic.records.size()) {
            line(p, b, t, label("No targets", p.language()), "Valid AIS messages are arriving.");
            return;
        }
        line(p, b, t, label(status, p.language()), label(advice(status, ais), p.language()),
             status != "Receiving" && status != "Streaming");
    });
    note(detail, name(sensors, i), endpoint(sensors, i));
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
                        if (!matches(source, it->source) || k++ != n) continue;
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
    for (auto item : instruments) {
        if (!item.installed(model.equipment) || (!supports(sensors, i, item.key) && item.key != e.quantity))
            continue;
        info(detail, [get, i, item](Painter& p, Rect b, const Theme& t) {
            auto r = get(item);
            r.label = label(r.label, p.language());
            r.value = label(r.value, p.language());
            if (r.available && r.receiver == i)
                line(p, b, t, r.label + " · " + r.value, r.source + " · " + r.age);
            else
                line(p, b, t, r.label, r.available ? "In use · " + r.source : r.value);
        });
    }
}
} // namespace helm
