#include "ui/drawing.hpp"
#include <uwd/controls/button.hpp>
#include <charconv>
#include <algorithm>
#include <cstdio>

namespace helm {
using namespace uwd;
using namespace vessel;
void Helm::addConnections() {
    using Tab = ConnectionEditor::Page;
    using Style = Button::Style;
    auto& e = editor;
    auto& d = e.draft;
    auto b = area.body;
    b.width = std::min(610.f, b.width - 8);
    b.height = std::min(470.f, b.height - 8);
    b.x = middle(area.body).x - b.width / 2;
    b.y = middle(area.body).y - b.height / 2;
    ui.add<Illustration>([](Painter& p, Rect box, const Theme& t) {
          p.box(box, 12, t.panel, t.border, 1);
      }).set_bounds(b);
    auto row = [=](int y, int col = 0, int columns = 1) {
        float w = b.width / columns, h = b.height / 8;
        return Rect{b.x + w * col + 3, b.y + y * h + 2, w - 6, h - 4};
    };
    auto button = [this](Rect r, std::string title, std::function<void()> action,
                         Style style = Style::plain) {
        auto& control = ui.add<Button>(std::move(title), style);
        control.set_bounds(r);
        control.on_tap = [this, action = std::move(action)] {
            editor.changed = true;
            editor.message.clear();
            editor.testing = false;
            action();
        };
    };
    auto label = [this](Rect r, std::function<std::string()> text) {
        ui.add<Illustration>([text](Painter& p, Rect box, const Theme& t) {
              p.text(text(), middle(box), 16, t.text, Align::center, false, box.width - 12);
          }).set_bounds(r);
    };
    if (e.page == Tab::keypad) {
        label(row(0), [&e] {
            return e.buffer.size() > 30 ? "..." + e.buffer.substr(e.buffer.size() - 30) : e.buffer;
        });
        std::string keys = e.upper ? "1234567890QWERTYUIOPASDFGHJKLZXCVBNM.:/-_[]"
                                   : "1234567890qwertyuiopasdfghjklzxcvbnm.:/-_[]";
        for (size_t i = 0; i < keys.size(); ++i)
            button(row(1 + int(i / 8), int(i % 8), 8), std::string(1, keys[i]), [&e, c = keys[i]] {
                if (e.buffer.size() < 256) e.buffer += c;
            });
        button(row(6, 3, 8), "Aa", [&e] { e.upper = !e.upper; });
        button(row(6, 4, 8), "<", [&e] {
            if (!e.buffer.empty()) e.buffer.pop_back();
        });
        button(row(7, 0, 3), "Cancel", [&e] { e.page = Tab::list; });
        button(row(7, 1, 3), "Clear", [&e] { e.buffer.clear(); });
        button(
            row(7, 2, 3), "Done",
            [&e] {
                e.page = Tab::list;
                e.accept(e.buffer);
            },
            Style::primary);
        return;
    }
    auto edit = [&](int y, std::string title, std::string value, std::function<void(std::string)> apply) {
        button(row(y), title + value, [&e, value, apply] {
            e.accept = apply;
            e.buffer = value;
            e.page = Tab::keypad;
        });
    };
    button(
        row(0, 0, 2), "Connections", [&e] { e.page = Tab::list; },
        e.page == Tab::list ? Style::primary : Style::plain);
    button(
        row(0, 1, 2), "Data sources", [&e] { e.page = Tab::sources; },
        e.page == Tab::sources ? Style::primary : Style::plain);
    auto count = d.inputs.size() + 2;
    button(row(1, 0, 3), "Previous", [&e, count] { e.index = (e.index + count - 1) % count; });
    const bool gps = e.index == 0;
    const bool remote = e.index == 1;
    Entry* entry = e.index >= 2 ? &d.inputs[e.index - 2] : nullptr;
    label(row(1, 1, 3), [entry, gps] {
        return entry ? "ID " + std::to_string(entry->input.id) : gps ? "GPSD" : "Signal K";
    });
    button(row(1, 2, 3), "Next", [&e, count] { e.index = (e.index + 1) % count; });
    if (e.page == Tab::sources) {
        if (entry) {
            button(row(2, 0, 3), "-10",
                   [entry] { entry->input.priority = std::max(0, entry->input.priority - 10); });
            label(row(2, 1, 3), [entry] { return "Priority " + std::to_string(entry->input.priority); });
            button(row(2, 2, 3), "+10",
                   [entry] { entry->input.priority = std::min(1000, entry->input.priority + 10); });
            button(row(3),
                   entry->input.independentMotion ? "Independent speed and course" : "Use motion from fix",
                   [entry] { entry->input.independentMotion = !entry->input.independentMotion; });
        } else
            label(row(2), [] { return "Default priority 0"; });
        button(row(4), "Recovery delay " + std::to_string(d.recoveryMs) + " ms",
               [&d] { d.recoveryMs = (d.recoveryMs + 500) % 5500; });
        if (entry) {
            button(row(5, 0, 3), "-10 cm", [entry] {
                auto& cm = entry->input.depthOffsetCm;
                cm = std::max(-1000, cm - 10);
            });
            label(row(5, 1, 3), [entry] {
                auto cm = entry->input.depthOffsetCm;
                return std::string(cm ? (cm < 0 ? "Keel " : "Surface ") : "Sensor ") + std::to_string(cm) +
                       " cm";
            });
            button(row(5, 2, 3), "+10 cm", [entry] {
                auto& cm = entry->input.depthOffsetCm;
                cm = std::min(1000, cm + 10);
            });
        } else
            label(row(5), [] { return "Highest priority wins. Loss switches immediately."; });
    } else if (e.page == Tab::events) {
        for (int i = 0; i < 4; ++i)
            label(row(i + 2), [this, i] {
                auto latest = vesselData.subscribe().take();
                if (!latest || latest->events.size() <= size_t(i)) return std::string("--");
                auto& item = latest->events[latest->events.size() - 1 - i];
                constexpr const char* names[]{"Lost", "Selected", "Expired", "Link", "Error", "AIS"};
                return "#" + std::to_string(item.sequence) + "   " + names[int(item.kind)] + "   ID " +
                       std::to_string(item.source) + "   peer " + std::to_string(item.peer);
            });
    } else if (e.page == Tab::preview) {
        for (int i = 0; i < 4; ++i)
            label(row(i + 2), [this, i] {
                auto snapshot = vesselData.snapshot();
                constexpr Q keys[]{Q::Position, Q::SpeedOverGroundKn, Q::DepthTransducerM, Q::ApparentWindKn};
                constexpr const char* labels[]{"Latitude (deg)", "SOG (kn)", "Depth (m)", "Wind (kn)"};
                std::string value = labels[i];
                if (!snapshot || !snapshot->value(keys[i])) return value + "   --";
                const auto& m = snapshot->data[keys[i]];
                double age = m.age_us(snapshot->data.now_us) / 1e6;
                if (snapshot->mode == vessel::Mode::live)
                    age += std::chrono::duration<double>(vessel::Clock::now() - snapshot->captured).count();
                char detail[96];
                std::snprintf(detail, sizeof detail, "  %.3f   ID %u   %.1f s", m.value, unsigned(m.source),
                              age);
                return value + detail;
            });
    } else {
        if (gps) {
            edit(2, "Host:port  ", d.gpsd, [&d](auto v) { d.gpsd = v; });
            edit(3, "Device  ", d.device, [&d](auto v) { d.device = v; });
            button(row(4), d.gpsd == "off" ? "Disabled · Auto discover" : "Disable GPSD",
                   [&d] { d.gpsd = d.gpsd == "off" ? "" : "off"; });
        } else if (remote) {
            edit(2, "Discovery URL  ", d.remote, [&d](auto v) { d.remote = v; });
            label(row(3), [] { return "No tokens or passwords"; });
            button(row(4), d.remoteEnabled ? "Enabled" : "Disabled",
                   [&d] { d.remoteEnabled = !d.remoteEnabled; });
        } else {
            auto& c = entry->input;
            const char* protocols[]{"NMEA 0183", "SeaTalk 1", "UBX", "AIS only"};
            const char* transports[]{"Serial", "TCP client", "UDP"};
            button(row(2, 0, 2), protocols[int(c.protocol)],
                   [&c] { c.protocol = Protocol((int(c.protocol) + 1) % 4); });
            button(row(2, 1, 2), transports[int(c.transport)],
                   [&c] { c.transport = Transport((int(c.transport) + 1) % 3); });
            edit(3, c.transport == Transport::serial ? "Device  " : "Address  ", c.address,
                 [&c](auto v) { c.address = v; });
            button(row(4, 0, 2),
                   (c.transport == Transport::serial ? "Baud  " : "Port  ") + std::to_string(c.portOrBaud),
                   [&c, &e] {
                       e.buffer = std::to_string(c.portOrBaud);
                       e.accept = [&c, &e](std::string v) {
                           int n{};
                           auto result = std::from_chars(v.data(), v.data() + v.size(), n);
                           if (result.ec == std::errc{} && result.ptr == v.data() + v.size())
                               c.portOrBaud = n;
                           else
                               e.message = "Invalid number";
                       };
                       e.page = Tab::keypad;
                   });
            button(row(4, 1, 2), entry->enabled ? "Enabled" : "Disabled",
                   [entry] { entry->enabled = !entry->enabled; });
        }
        button(row(5, 0, 3), "Add", [&e, &d] {
            if (d.inputs.size() >= 16) {
                e.message = "16 input limit";
                return;
            }
            uint8_t id = 11;
            while (std::ranges::any_of(d.inputs, [id](auto& item) { return item.input.id == id; }))
                ++id;
            d.inputs.push_back({{id, Protocol::ubx, Transport::tcp, "127.0.0.1", 10110}, false});
            e.index = d.inputs.size() + 1;
        });
        button(row(5, 1, 3), "Preview", [&e] { e.page = Tab::preview; });
        if (entry)
            button(
                row(5, 2, 3), "Delete",
                [&e, &d] {
                    d.inputs.erase(d.inputs.begin() + e.index - 2);
                    --e.index;
                },
                Style::danger);
    }
    label(row(6), [this, &e, remote, entry] {
        if (!e.message.empty()) return e.message;
        if (e.testing) {
            auto result = vesselData.probe();
            switch (result.state) {
            case ProbeState::testing:
                return std::string(result.open ? "Open · " : "Testing · ") + std::to_string(result.bytes) +
                       " bytes";
            case ProbeState::received:
                return std::to_string(result.bytes) + " bytes received · test only";
            case ProbeState::busy:
                return std::string("Port in use · check live stats");
            case ProbeState::silent:
                return std::string("Open · no data in 5 seconds");
            default:
                return std::string("Cannot open input");
            }
        }
        if (e.page == Tab::events) {
            auto latest = vesselData.subscribe().take();
            return "Recent events   ·   " + std::to_string(latest ? latest->missed : 0) +
                   " older events omitted";
        }
        if (e.page == Tab::preview) {
            auto view = vesselData.snapshot();
            if (view && entry)
                for (auto& health : view->connections) {
                    if (health.id != entry->input.id) continue;
                    auto elapsed =
                        std::chrono::duration<double>(vessel::Clock::now() - view->captured).count();
                    double uptime = (view->data.now_us - health.startedUs) / 1e6 + elapsed;
                    char detail[128];
                    std::snprintf(detail, sizeof detail, "%s   %.1f/s   %llu errors",
                                  health.connected ? "Online" : "Retrying",
                                  uptime > 0 ? health.messages / uptime : 0,
                                  static_cast<unsigned long long>(health.errors));
                    return std::string(detail);
                }
            return std::string(liveSession ? "Selected readings · saved settings" : "Demo readings");
        }
        if (!liveSession) return std::string("Demo · no live inputs");
        if (remote) {
            auto snapshot = vesselData.snapshot();
            if (snapshot)
                for (const auto& health : snapshot->connections)
                    if (health.id == 200)
                        return std::string(health.connected ? "Streaming" : "Offline") + " · " +
                               std::to_string(health.errors) + " errors";
            return std::string("No active remote connection");
        }
        if (entry) {
            auto snapshot = vesselData.snapshot();
            if (snapshot)
                for (auto& h : snapshot->connections)
                    if (h.id == entry->input.id)
                        return std::string(h.connected ? "Online" : "Retrying") + " · " +
                               std::to_string(h.messages) + " received · " + std::to_string(h.errors) +
                               " errors";
            return std::string("Not active");
        }
        if (!gpsEndpoint.empty() || !gpsDevice.empty())
            return std::string("Environment overrides GPSD settings");
        return std::string("Blank fields use discovery");
    });
    button(row(7, 0, 3), "Cancel", [this] { open(Panel::settings); });
    if (e.page == Tab::preview || e.page == Tab::events) {
        button(row(7, 1, 3), e.page == Tab::preview ? "Events" : "Readings",
               [&e] { e.page = e.page == Tab::preview ? Tab::events : Tab::preview; });
    } else
        button(row(7, 1, 3), liveSession && !remote ? "Test" : "Check", [this, &e, &d, entry, remote] {
            if (!d.valid()) {
                e.message = "Invalid address, port or baud";
                return;
            }
            if (!liveSession || remote) {
                e.message = "Settings valid · no live test";
                return;
            }
            vessel::Input probe{199, Protocol::nmea0183, Transport::tcp,
                                d.gpsd.empty() ? "127.0.0.1" : d.gpsd, 2947};
            if (entry)
                probe = entry->input;
            else {
                if (d.gpsd == "off") {
                    e.message = "GPSD disabled";
                    return;
                }
                auto split = probe.address.rfind(':');
                if (split != std::string::npos && probe.address.back() != ']') {
                    auto end = probe.address.data() + probe.address.size();
                    auto result = std::from_chars(probe.address.data() + split + 1, end, probe.portOrBaud);
                    if (result.ec != std::errc{} || result.ptr != end) {
                        e.message = "Invalid port";
                        return;
                    }
                    probe.address.resize(split);
                }
            }
            e.testing = vesselData.test(probe);
            if (!e.testing) e.message = "Cannot test this input";
        });
    button(
        row(7, 2, 3), "Save",
        [this, &e, &d] {
            if (!d.valid()) {
                e.message = "Invalid address, port or baud";
                return;
            }
            if (!d.save(sensorFile)) {
                e.message = "Cannot save connections";
                return;
            }
            sensors = d;
            configError = false;
            connect(sensors);
            open(Panel::settings);
        },
        Style::primary);
}
} // namespace helm
