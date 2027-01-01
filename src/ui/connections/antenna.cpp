/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#include "boat.hpp"
#include <uwd/controls/form.hpp>
#include <uwd/controls/keyboard.hpp>
#include <uwd/controls/text_input.hpp>

namespace helm {
using namespace boat;
namespace {
class Deck final : public Widget {
    Placement& draft;
    Rect hull() const {
        auto b = bounds();
        const float height = std::max(1.f, b.height - 56);
        const float width = std::max(1.f, std::min(height * .46f, b.width - 110));
        const auto c = middle(b);
        return {c.x - width / 2, c.y - height / 2, width, height};
    }
    bool on_gesture(const Gesture& event) override {
        using Kind = Gesture::Kind;
        if (event.kind == Kind::press || event.kind == Kind::drag_begin) return true;
        if (event.kind != Kind::tap && event.kind != Kind::drag && event.kind != Kind::drag_end)
            return false;
        auto b = hull();
        auto c = middle(b);
        draft.set(0, draft.length * std::clamp((c.y - event.position.y) / b.height, -.5f, .5f));
        draft.set(1, draft.beam * std::clamp((event.position.x - c.x) / b.width, -.5f, .5f));
        changed();
        return true;
    }
    void draw(Frame& frame) override {
        auto& p = frame.paint;
        const auto& t = frame.theme;
        auto b = hull();
        auto c = middle(b);
        frame.readout("GNSS antenna diagram");
        p.box(bounds(), 10, t.panel);
        auto caption = [&](const char* text, Point at, Color color, float width) {
            p.text(label(text, p.language()), at, 15, color, Align::center, true, width);
        };
        caption("Bow", {c.x, b.y - 14}, t.text, b.width);
        caption("Stern", {c.x, b.bottom() + 14}, t.text, b.width);
        const float side = (bounds().width - b.width) / 2;
        caption("Port side", {bounds().x + side / 2, c.y}, t.port, side - 6);
        caption("Starboard", {b.right() + side / 2, c.y}, t.starboard, side - 6);
        for (float sign : {-1.f, 1.f}) {
            Point last{c.x, b.y};
            for (Point k : {Point{.28f,.15f}, {.46f,.33f}, {.5f,.55f}, {.45f,.85f}, {.37f,1.f}, {0,1.f}}) {
                Point next{c.x + sign * b.width * k.x, b.y + b.height * k.y};
                p.triangle(c, last, next, t.face);
                p.line(last, next, 2, t.text);
                last = next;
            }
        }
        p.line({c.x, b.y}, {c.x, b.bottom()}, 1, t.muted);
        p.line({b.x, c.y}, {b.right(), c.y}, 1, t.muted);
        auto a = draft.offsets();
        if (a && a->forward) {
            c.x += b.width * float(std::clamp(*a->starboard / draft.beam, -.7, .7));
            c.y -= b.height * float(std::clamp(*a->forward / draft.length, -.54, .54));
        }
        p.disc(c, 17, a && a->forward ? t.amber : t.face, t.amber, 2);
        p.icon(Icon::sensor_gps_full, {c.x - 12, c.y - 12, 24, 24}, a && a->forward ? t.background : t.amber);
    }

  public:
    explicit Deck(Placement& d) : draft(d) {}
    std::function<void()> changed;
};
} // namespace

ConnectionEditor::Receivers Helm::antennaSources() const {
    ConnectionEditor::Receivers result;
    if (model.gps) result.active = model.gps->receiver;
    if (result.active.connection == gpsSource) {
        result.gpsd = result.active;
    } else if (model.readings && model.readings->mode == vessel::Mode::live &&
               model.readings->gpsStatus == Status::valid) {
        result.gpsd = gpsdReceiver(model.readings->endpoint, model.readings->device);
    } else {
        const auto& saved = sensors.gpsd == "off" ? sensors.disabledEndpoint : sensors.gpsd;
        const auto& pin = gpsDevice.empty() ? sensors.device : gpsDevice;
        if (!pin.empty()) result.gpsd = gpsdReceiver(gpsEndpoint.empty() ? saved : gpsEndpoint, pin);
    }
    return result;
}

void Helm::addAntennas() {
    auto& e = editor;
    auto& draft = e.placement;
    const auto body = area.body;
    const bool choose = e.page == Tab::antennas;
    action(ui, choose ? "Back" : "Cancel", [this] { connectionBack(); }).set_bounds({10, body.y + 5, 90, 48});
    ui.add<Illustration>([&e, choose](Painter& p, Rect b, const Theme& t) {
          auto subtitle = choose ? label("Choose receiver", p.language()) : e.placement.title;
          line(p, b, t, label("Antenna position", p.language()),
               e.message.empty() ? subtitle : label(e.message, p.language()), !e.message.empty());
      }).set_bounds({105, body.y, body.width - 115, 58});
    const bool diagram = !choose && draft.length > 0 && draft.beam > 0;
    const float left = diagram && body.width >= 670 ? std::min(body.width * .38f, body.width - 500) : 10;
    ui.set_insets({left, body.y + 60, 10, 6});
    auto& form = ui.add<Form>();
    form.set_padding(1);
    form.set_gap(6);
    e.list = &form;
    if (choose) {
        const bool all = e.history.back().page == Tab::sources;
        e.listed = antennaSources();
        const auto hull = vesselGeometry();
        for (size_t i = 0; i < sensors.inputs.size() + 2; ++i) {
            if ((!all && i != e.index) || !sensors.supports(i, Device::gnss)) continue;
            const unsigned source = id(sensors, i);
            const auto title = name(sensors, i);
            auto offer = [&](GnssReceiver key) {
                auto rx = title;
                if (!key.identity.empty()) rx += " · " + deviceName(key.identity);
                auto a = sensors.antenna(key);
                auto& row = form.add<HelmButton>(
                    rx,
                    [this, rx, key, a](Painter& p, Rect b, const Theme& t) {
                        p.box(b, 8, t.panel);
                        auto status = label(a == Antenna{} ? "Not set" : "Configured", p.language());
                        if (model.gps && model.gps->receiver == key)
                            status += " · " + label("In use now", p.language());
                        line(p, b, t, rx, status);
                    },
                    [this, &e, &draft, rx, key, a, hull] {
                        draft = {key, rx, hull.lengthMeters.value_or(0), hull.beamMeters.value_or(0),
                                 dimensionsInFeet ? .3048 : 1.};
                        draft.set(0, a.forward);
                        draft.set(1, a.starboard);
                        draft.set(2, a.elevation);
                        e.visit(Tab::antenna);
                    });
                form.set_size(row, 62);
            };
            if (i >= 2 && sensors.inputs[i - 2].input.transport != Transport::udp) {
                offer({source, {}});
                continue;
            }
            // Discovery, shared listeners and feeds need an actual receiver identity.
            const auto& identified = source == gpsSource ? e.listed.gpsd : e.listed.active;
            if (identified.connection == source) offer(identified);
            for (const auto& [key, offsets] : sensors.antennas)
                if (key.connection == source && key != identified) offer(key);
            if (identified.connection != source)
                note(form, title, label("Use a live fix to identify a new receiver", ui.language()));
        }
        form.scroll_to(e.offset);
        return;
    }

    auto edited = [this, &e] {
        e.message.clear();
        e.placement.warned = false;
        ui.invalidate();
    };
    Deck* deck = nullptr;
    if (diagram) {
        if (left > 10) {
            deck = &ui.add<Deck>(draft);
            deck->set_bounds({10, body.y + 60, left - 20, body.height - 66});
        } else {
            deck = &form.add<Deck>(draft);
            form.set_size(*deck, 168);
        }
    }
    const char* titles[]{"Longitudinal", "Lateral", "Elevation"};
    const char* sides[][2]{{draft.length > 0 ? "From bow" : "Forward", draft.length > 0 ? "From stern" : "Aft"},
                           {"Starboard", "Port side"}, {"Above waterline", "Below waterline"}};
    std::array<TextInput*, 3> inputs;
    std::array<Button*, 3> switches;
    for (size_t i = 0; i < draft.fields.size(); ++i) {
        auto& f = draft.fields[i];
        const auto title = label(titles[i], ui.language()) + (dimensionsInFeet ? " (ft)" : " (m)");
        auto& row = form.add_field<Row>(title);
        row.set_padding(0);
        auto& input = row.add<TextInput>(f.digits, InputKind::number);
        inputs[i] = &input;
        input.set_max_length(12);
        input.set_placeholder("—");
        input.on_change = [&f, edited](std::string_view digits) {
            f.digits = digits;
            edited();
        };
        auto& side = action(row, sides[i][f.negative], [&f, &e, edited] {
            f.negative = !f.negative;
            edited();
            e.changed = true;
        });
        switches[i] = &side;
        row.set_grow(side, 1.25f);
    }
    auto refresh = [this, &draft, inputs, switches, sides, edited] {
        for (size_t i : {0, 1}) {
            inputs[i]->set_text(draft.fields[i].digits);
            switches[i]->set_text(label(sides[i][draft.fields[i].negative], ui.language()));
        }
        edited();
    };
    if (deck) deck->changed = refresh;
    auto& buttons = form.add<Row>();
    buttons.set_padding(0);
    action(buttons, "Center", [&draft, refresh] {
        draft.set(0, 0.);
        draft.set(1, 0.);
        refresh();
    });
    action(buttons, "Clear", [&draft, refresh] {
        draft.set(0, {});
        draft.set(1, {});
        refresh();
    });
    if (configError) note(form, "Invalid profile", "Saving replaces the existing file.");
    action(form, "Save", [this, &draft, &e] {
        auto a = draft.offsets();
        if (!a) {
            e.message = "Enter both distances or clear both";
        } else if (draft.outside(*a) && !draft.warned) {
            e.message = "Outside hull · tap Save again to confirm";
            draft.warned = true;
        } else {
            auto pending = sensors;
            if (*a == Antenna{}) pending.antennas.erase(draft.receiver);
            else pending.antennas[draft.receiver] = *a;
            if (pending.save(sensorFile)) {
                sensors = std::move(pending);
                configError = false;
                if (model.gps) applyAntenna(model.gps->receiver);
                connectionBack();
                return;
            }
            e.message = "Save failed · previous settings kept";
        }
        ui.invalidate();
    }, Style::primary);
    ui.add<Keyboard>();
}
} // namespace helm
