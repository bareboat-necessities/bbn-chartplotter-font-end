/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "instruments.hpp"
#include "vessel_data/api/serial.hpp"
#include <uwd/controls/form.hpp>
#include <uwd/controls/keyboard.hpp>
#include <uwd/controls/choices.hpp>
#include <uwd/controls/network_input.hpp>

namespace helm {
using namespace boat;
namespace {
std::string suggestion(const ConnectionEditor& e, Language lang) {
    if (!e.index) return label("GPS service", lang);
    if (e.index == 1) return "Signal K";
    const auto& c = e.draft.inputs[e.index - 2].input;
    std::string title = e.device != Device::none      ? label(instruments[size_t(e.device)].title, lang)
                        : c.protocol == Protocol::ais ? label("AIS receiver", lang)
                        : c.protocol == Protocol::ubx ? "GNSS"
                                                      : protocols[int(c.protocol)];
    std::string detail;
    if (c.transport == Transport::serial)
        detail = portLabel(c.address);
    else if (c.transport == Transport::udp)
        detail = "UDP " + e.port;
    else
        detail = c.address;
    if (detail.empty()) return title;
    if (detail.size() > 44) {
        // Udev generally places the serial number at the end.
        if (detail.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_ .:-") !=
            std::string::npos)
            return title;
        detail = detail.substr(0, 28) + "…" + detail.substr(detail.size() - 12);
    }
    return title + " · " + detail;
}
std::string describe(ProbeResult result) {
    switch (result.state) {
    case ProbeState::testing:
        if (result.baud) return "Testing · " + std::to_string(result.baud) + " baud";
        return "Testing · " + std::to_string(result.bytes) + " bytes";
    case ProbeState::busy:
        return "Port in use · live input unchanged";
    case ProbeState::noBaud:
        return "No matching baud rate";
    case ProbeState::received:
        if (result.baud) return std::to_string(result.baud) + " baud";
        return std::to_string(result.bytes) + " bytes · format unverified";
    case ProbeState::silent:
        return "Open · no bytes in 5 seconds";
    default:
        return "Cannot open input";
    }
}
bool urlValid(std::string_view url) {
    if (!url.starts_with("http://") && !url.starts_with("https://")) return false;
    url.remove_prefix(url.find("://") + 3);
    return HostInput::valid_server(url.substr(0, url.find('/'))) &&
           url.find_first_of("@?#\\ ") == std::string_view::npos;
}
void enable(Preferences& p, size_t index, bool on) {
    if (index == 1) p.remoteEnabled = on;
    if (index >= 2) p.inputs[index - 2].enabled = on;
    if (index == 0) {
        if (!on && p.gpsd != "off") {
            p.disabledEndpoint = p.gpsd;
            p.gpsd = "off";
        }
        if (on && p.gpsd == "off") p.gpsd = p.disabledEndpoint;
    }
}
} // namespace

void ConnectionEditor::begin(size_t i) {
    index = i;
    removing = false;
    suggestName = (!i ? draft.gpsName : i == 1 ? draft.remoteName : draft.inputs.at(i - 2).name).empty();
    if (!i) {
        host = draft.gpsd == "off" ? draft.disabledEndpoint : draft.gpsd;
        automatic = host.empty();
        auto split = host.rfind(':');
        gpsPort = "2947";
        if (split != std::string::npos && host.back() != ']') {
            gpsPort = host.substr(split + 1);
            host.resize(split);
        }
    } else if (i >= 2)
        port = std::to_string(draft.inputs.at(i - 2).input.portOrBaud);
    visit(Page::form, focus);
}

void Helm::connectionBack() {
    auto& e = editor;
    if (e.testing) vesselData.cancelTest();
    e.calibrating = e.preferring = false;
    if (!e.back())
        leave(Panel::settings);
    else if (e.page <= Tab::details) {
        e.draft = sensors;
        if (e.index >= sensors.inputs.size() + 2) e.index = 0;
    }
}

void Helm::reviewConnections() {
    auto& e = editor;
    if (e.index >= 2 && e.index < sensors.inputs.size() + 2 && !e.removing) {
        auto& previous = sensors.inputs[e.index - 2].input;
        auto& next = e.pending.inputs[e.index - 2].input;
        const bool replaced = previous.address != next.address || previous.transport != next.transport ||
                              previous.protocol != next.protocol ||
                              (previous.transport != Transport::serial && previous.portOrBaud != next.portOrBaud);
        if (replaced || previous.portOrBaud != next.portOrBaud) {
            e.pending.preferred.forget(previous.id);
            if (replaced) e.pending.forgetAntennas(previous.id);
            next.depthOffsetCm = 0;
            next.depthPeer.reset();
        }
    }
    if (e.pending.remote != sensors.remote) e.pending.forgetAntennas(200);
    if (!e.pending.valid()) {
        e.message = "Check address, device name and port";
        ui.invalidate();
        return;
    }
    auto before = sensors.options(gpsEndpoint, gpsDevice);
    auto after = e.pending.options(gpsEndpoint, gpsDevice);
    e.reconnect =
        liveSession && (before.inputs != after.inputs || before.endpoint != after.endpoint ||
                        before.device != after.device || before.signalk != after.signalk ||
                        before.recovery != after.recovery || before.gpsPriority != after.gpsPriority ||
                        before.remotePriority != after.remotePriority || before.preferred != after.preferred);
    if (e.testing) vesselData.cancelTest();
    e.testing = false;
    e.visit(Tab::confirm);
}

void Helm::saveConnections() {
    auto& e = editor;
    if ((e.preferring && e.proposal) || e.calibrating) {
        refreshGps();
        auto s = model.readings;
        const auto key = vessel::Q::DepthTransducerM;
        const bool valid =
            s && (e.preferring ? eligible(model, e.device, e.proposal)
                               : s->data[key].valid && s->data[key].receiver() == e.transducer &&
                                     std::chrono::microseconds(s->data[key].age_us(s->data.now_us)) +
                                             (Clock::now() - s->captured) <=
                                         lifetime);
        if (!valid) {
            e.message = "Reading changed · review again";
            ui.invalidate();
            return;
        }
    }
    if (!e.pending.save(sensorFile)) {
        e.message = "Save failed · previous settings kept";
        ui.invalidate();
        return;
    }
    sensors = e.pending;
    configError = false;
    if (e.reconnect) connect(sensors);
    if (e.preferring) {
        auto device = e.device;
        e = {};
        e.focus = int(device);
        e.changed = true;
        return;
    }
    auto index = e.removing ? 0 : e.index;
    e = {};
    e.draft = sensors;
    e.index = index;
    e.visit(Tab::devices);
    if (!area.compact && area.body.width >= 700)
        e.focus = int(index);
    else if (index || !sensors.inputs.empty())
        e.visit(Tab::check, int(index));
}

void Helm::addConnections() {
    auto& e = editor;
    if (e.page <= Tab::details) return addOverview();
    if (e.page == Tab::antennas || e.page == Tab::antenna) return addAntennas();
    if (e.page == Tab::sources || e.page == Tab::depth) return addSources();
    auto& d = e.draft;
    auto i = e.index;
    const auto frame = area.body;
    ui.set_insets({10, frame.y + 60, 10, 6});
    action(ui, "Cancel", [this] { connectionBack(); }).set_bounds({12, frame.y + 6, 94, 48});
    std::string title;
    auto& form = ui.add<Form>();
    e.list = &form;
    form.set_gap(4);
    form.set_padding(2);
    auto button = [&](std::string text, auto fn, Style style = Style::plain) -> Button& {
        return action(form, text, fn, style);
    };
    auto gotoPage = [&e, this](Tab tab) {
        if (e.testing) vesselData.cancelTest();
        e.testing = false;
        e.visit(tab);
    };
    if (e.page == Tab::add || e.page == Tab::network) {
        title = e.page == Tab::add ? "Add device" : "Boat network";
        auto create = [this, &e](Transport transport) {
            e.draft = sensors;
            if (e.draft.inputs.size() >= 16) return;
            uint8_t next = 11;
            while (std::ranges::any_of(e.draft.inputs, [next](auto& item) { return item.input.id == next; }))
                ++next;
            auto serial = transport == Transport::serial;
            const auto protocol = e.device == Device::ais    ? Protocol::ais
                                  : e.device != Device::none ? Protocol::nmea0183
                                  : serial                   ? Protocol::ubx
                                                             : Protocol::ais;
            e.draft.inputs.push_back(
                {{next, protocol, transport, transport == Transport::udp ? "0.0.0.0" : "",
                  serial ? autoBaud : 10110},
                 false});
            e.begin(e.draft.inputs.size() + 1);
        };
        if (e.page == Tab::add) {
            note(form, "How does it connect?",
                 sensors.inputs.size() >= 16 ? "16 local inputs saved · remove one to add another"
                                             : "New inputs start disabled");
            button("USB or serial cable", [create] {
                create(Transport::serial);
            }).set_enabled(sensors.inputs.size() < 16);
            button("Boat network", [gotoPage] {
                gotoPage(Tab::network);
            }).set_enabled(sensors.inputs.size() < 16);
            for (size_t k : {0, 1}) {
                if (!k && e.device != Device::none && e.device != Device::gnss) continue;
                button(k ? "Signal K server" : "GPS service", [this, &e, k] {
                    e.draft = sensors;
                    e.begin(k);
                });
            }
        } else {
            button("Connect to TCP host", [create] { create(Transport::tcp); });
            button("Listen on UDP", [create] { create(Transport::udp); });
        }
    } else if (e.page == Tab::ports || e.page == Tab::baud || e.page == Tab::protocol) {
        auto& c = d.inputs.at(i - 2).input;
        if (e.page == Tab::ports) {
            title = "Serial port";
            button("Enter manually", [&e] { e.back(); });
            for (const auto& path : serialPorts()) {
                auto& row = form.add<HelmButton>(
                    path,
                    [path](Painter& p, Rect b, const Theme& t) {
                        p.box(b.inset(1), 7, t.face, t.border, 1);
                        line(p, b, t, portLabel(path), path);
                    },
                    [&e, &c, path] {
                        c.address = path;
                        e.back();
                    });
                form.set_size(row, 62);
            }
        } else if (e.page == Tab::baud) {
            title = "Baud rate";
            button("Auto", [&e, &c] {
                c.portOrBaud = autoBaud;
                e.back();
            });
            for (int value : baudRates)
                button(std::to_string(value), [&e, &c, value] {
                    c.portOrBaud = value;
                    e.back();
                });
        } else {
            title = "Data format";
            for (int k : {3, 2, 1, 0})
                button(protocols[k], [&c, &e, k] {
                    c.protocol = Protocol(k);
                    e.back();
                });
        }
    } else if (e.page == Tab::menu) {
        title = "Device menu";
        note(form, name(sensors, i), endpoint(sensors, i));
        bool enabled = !i       ? sensors.gpsd != "off"
                       : i == 1 ? sensors.remoteEnabled
                                : sensors.inputs[i - 2].enabled;
        if (i != 1 || enabled || Service::signalKSupported())
            button(enabled ? "Disable" : "Enable", [this, &e, i, enabled] {
                e.pending = sensors;
                e.removing = false;
                e.activating = !enabled;
                enable(e.pending, i, !enabled);
                reviewConnections();
            });
        button("Advanced", [this, &e, gotoPage] {
            e.draft = sensors;
            e.removing = false;
            gotoPage(Tab::advanced);
        });
        button(
            "Remove",
            [this, &e, i] {
                e.pending = sensors;
                e.pending.preferred.forget(id(sensors, i));
                e.pending.forgetAntennas(id(sensors, i));
                if (i >= 2)
                    e.pending.inputs.erase(e.pending.inputs.begin() + i - 2);
                else if (i) {
                    e.pending.remoteEnabled = false;
                    e.pending.remote.clear();
                    e.pending.remoteName.clear();
                } else {
                    e.pending.gpsName.clear();
                    e.pending.gpsd = "off";
                    e.pending.device.clear();
                    e.pending.disabledEndpoint.clear();
                }
                e.removing = true;
                reviewConnections();
            },
            Style::danger);
    } else if (e.page == Tab::confirm) {
        title = e.removing ? "Remove device?" : "Review changes";
        if (e.preferring) {
            note(form, label(instruments[size_t(e.device)].title, ui.language()),
                 e.proposal ? name(sensors, i) : label("Automatic", ui.language()));
            note(form, label("Other device preferences stay unchanged", ui.language()));
        } else {
            note(form, name(e.removing ? sensors : e.pending, i),
                 endpoint(e.removing ? sensors : e.pending, i));
            if (sensors.preferred != e.pending.preferred)
                note(form, label("Reset affected devices to automatic", ui.language()));
        }
        if (e.calibrating) {
            const auto& before = sensors.inputs[i - 2].input;
            const int cm = e.pending.inputs[i - 2].input.depthOffsetCm;
            if (!cm && before.depthOffsetCm && before.depthPeer && *before.depthPeer != e.transducer.peer)
                note(form, "Clear previous sender’s correction", "Use raw depth for this input");
            else
                note(form, "Depth correction", number(cm / 100., "%.2f m"));
        }
        if (!e.removing && i >= 2 && i < sensors.inputs.size() + 2 && !e.calibrating &&
            sensors.inputs[i - 2].input.depthOffsetCm != e.pending.inputs[i - 2].input.depthOffsetCm)
            note(form, "Changing the input resets depth correction");
        if (e.pending.antennas.size() < sensors.antennas.size())
            note(form, label("Antenna settings will be removed", ui.language()));
        if (configError) note(form, "Invalid profile", "Saving replaces the existing file.");
        if (!e.preferring && !i && (!gpsEndpoint.empty() || !gpsDevice.empty()))
            note(form, "GPSD environment override", "Saved values may not take effect.");
        if (e.removing || !e.activating)
            note(form, e.removing ? "Remove this saved receiver" : "Keep receiver disabled");
        if (e.reconnect)
            note(form, "All live inputs will reconnect", "Navigation may pause until data returns.");
        else
            note(form, liveSession ? "No interruption to live inputs" : "Live hardware stays off");
        if (!e.preferring && i < sensors.inputs.size() + 2) {
            auto source = id(sensors, i);
            info(form, [this, source](Painter& p, Rect b, const Theme& t) {
                std::string affected;
                if (liveSession && model.readings) {
                    for (auto instrument : instruments) {
                        if (!selectable(instrument.device)) continue;
                        for (auto f : fields) {
                            if (f.device() != instrument.device || !f.installed(model.equipment)) continue;
                            const auto& m = model.readings->data[f.key];
                            if (!m.valid || !matchesSource(source, m.source)) continue;
                            if (!affected.empty()) affected += " · ";
                            affected += label(instrument.title, p.language());
                            break;
                        }
                    }
                }
                line(p, b, t, label("In use now", p.language()),
                     affected.empty() ? label("No data", p.language()) : affected);
            });
        }
        button(
            e.removing    ? "Confirm removal"
            : e.reconnect ? "Save & reconnect"
                          : "Save",
            [this] { saveConnections(); }, e.removing ? Style::danger : Style::primary);
    } else if (e.page == Tab::advanced) {
        title = "Advanced";
        auto& rank = i >= 2 ? d.inputs[i - 2].input.priority : i == 1 ? d.remotePriority : d.gpsPriority;
        auto& priority = form.add_field<NumberInput>(
            label("Priority", ui.language()),
            NumberInput::Options{.value = double(rank), .high = 1000, .step = 10});
        priority.on_change = [&rank](double v) { rank = int(v); };
        if (i >= 2) {
            auto& c = d.inputs[i - 2].input;
            auto& motion = form.add_field<Switch>(label("Motion", ui.language()),
                                                  label("Independent speed and course", ui.language()),
                                                  c.independentMotion);
            motion.on_change = [&c](bool on) { c.independentMotion = on; };
        }
        auto& delay = form.add_field<NumberInput>(
            label("Shared recovery", ui.language()),
            NumberInput::Options{.value = double(d.recoveryMs), .high = 60000, .step = 500, .unit = "ms"});
        delay.on_change = [&d](double v) { d.recoveryMs = int(v); };
        button(
            "Review changes",
            [this, &e] {
                e.activating = true;
                e.pending = e.draft;
                reviewConnections();
            },
            Style::primary);
    } else {
        title = i == 0                                                 ? "GPS service"
                : i == 1                                               ? "Signal K server"
                : d.inputs[i - 2].input.transport == Transport::serial ? "USB or serial cable"
                                                                       : "Boat network";
        std::vector<TextInput*> fields;
        auto bindField = [&](TextInput& input, std::string& value) {
            fields.push_back(&input);
            input.on_change = [this, &e, &value, &form, &input](std::string_view text) {
                value = text;
                form.set_error(input, {});
                e.message.clear();
                if (e.testing) vesselData.cancelTest();
                e.testing = false;
            };
        };
        auto field = [&](std::string title, std::string& value, size_t max = 128) -> TextInput& {
            auto& input = form.add_field<TextInput>(label(title, ui.language()), value);
            input.set_max_length(max);
            bindField(input, value);
            return input;
        };
        PortInput* port = nullptr;
        auto addPort = [&](std::string& value) {
            port = &form.add_field<PortInput>(label("Port", ui.language()), value);
            bindField(*port, value);
            form.set_validator(*port, [port]() -> Label {
                return port->value() ? "" : label("Enter a port from 1 to 65535", language());
            });
        };
        auto* entry = i >= 2 ? &d.inputs[i - 2] : nullptr;
        auto* c = entry ? &entry->input : nullptr;
        const bool gated = i == 1 && !Service::signalKSupported();
        if (!i) {
            if (!gpsEndpoint.empty() || !gpsDevice.empty())
                note(form, "Environment override",
                     std::string(gpsEndpoint.empty() ? "" : "BBN_GPSD ") +
                         (gpsDevice.empty() ? "" : "BBN_GPSD_DEVICE"));
            auto& discover =
                form.add_field<Switch>("GPSD", label("Discover automatically", ui.language()), e.automatic);
            discover.on_change = [&e, this](bool on) {
                if (e.testing) vesselData.cancelTest();
                e.testing = false;
                e.automatic = on;
                e.changed = true;
            };
            if (!e.automatic) {
                auto& host = form.add_field<HostInput>(label("Host", ui.language()), e.host);
                host.set_max_length(250); // Leave space for the colon and five port digits.
                bindField(host, e.host);
                form.set_validator(host, [&host]() -> Label {
                    return host.valid() && host.text() != "off" ? "" : label("Enter a GPSD host", language());
                });
                addPort(e.gpsPort);
            }
            auto& pin = field("GPSD device", d.device, 127);
            pin.set_placeholder("Optional device path");
            form.set_validator(pin, [&d]() -> Label {
                return d.device.find_first_of("\"\\") == std::string::npos ? "" : "Invalid device path";
            });
        } else if (i == 1) {
            auto& url = field("Discovery URL", d.remote, 512);
            url.set_placeholder("http://boat.local:3000/signalk");
            form.set_validator(url, [&d]() -> Label {
                return urlValid(d.remote) ? "" : "Use HTTP(S) without credentials or query";
            });
        } else {
            bool serial = c->transport == Transport::serial;
            bool udp = c->transport == Transport::udp;
            auto& format =
                form.add_field<Button>(label("Data format", ui.language()), protocols[int(c->protocol)]);
            format.on_tap = [gotoPage] { gotoPage(Tab::protocol); };
            if (serial) {
                auto& address = field("Serial port", c->address, 320);
                address.set_placeholder("Enter port or choose below");
                form.set_validator(address, [c]() -> Label {
                    return Preferences::serialPort(c->address) ? "" : label("Enter a serial port", language());
                });
                button("Available ports", [gotoPage] { gotoPage(Tab::ports); });
                auto& rate = form.add_field<Button>(label("Baud rate", ui.language()),
                                                    c->portOrBaud ? std::to_string(c->portOrBaud)
                                                                  : label("Auto", ui.language()));
                rate.on_tap = [gotoPage] { gotoPage(Tab::baud); };
            } else {
                if (udp) {
                    auto& address =
                        form.add_field<IPv4Input>(label("UDP listen address", ui.language()), c->address);
                    address.set_placeholder("0.0.0.0");
                    bindField(address, c->address);
                    form.set_validator(address, [&address]() -> Label {
                        return address.valid() ? "" : label("Enter an IPv4 listen address", language());
                    });
                } else {
                    auto& host = form.add_field<HostInput>(label("TCP host", ui.language()), c->address);
                    host.set_placeholder(label("Host or IP address", ui.language()));
                    bindField(host, c->address);
                    form.set_validator(host, [&host]() -> Label {
                        return host.valid() ? "" : label("Enter a host or IP address", language());
                    });
                }
                addPort(e.port);
            }
        }
        auto& nameValue = entry ? entry->name : i ? d.remoteName : d.gpsName;
        auto suggest = [this, &e, &nameValue] {
            if (e.suggestName) nameValue = suggestion(e, ui.language());
        };
        suggest();
        auto& text = field("Device name", nameValue);
        fields.pop_back();
        for (auto* source : fields) {
            source->on_change = [change = source->on_change, suggest, &text, &nameValue, &e](auto v) {
                change(v);
                if (e.suggestName) {
                    suggest();
                    text.set_text(nameValue);
                }
            };
        }
        text.on_change = [change = text.on_change, &e](auto v) {
            e.suggestName = false;
            change(v);
        };
        text.set_placeholder(suggestion(e, ui.language()));
        form.set_validator(text, [&text]() -> Label {
            return text.text().size() <= 128 ? "" : label("Use a shorter name", language());
        });
        auto prepare = [&form, &d, &e, c, i, port, suggest, &text, &nameValue] {
            if (!form.validate()) return false;
            if (c && c->transport == Transport::serial) {
                c->address = stablePort(c->address);
                suggest();
                text.set_text(nameValue);
            } else if (c)
                c->portOrBaud = *port->value();
            if (!i) d.gpsd = e.automatic ? "" : e.host + ":" + e.gpsPort;
            return true;
        };
        const bool testable = liveSession && i != 1 && (i || (!e.automatic && gpsEndpoint.empty()));
        auto& test = form.add<Row>();
        form.set_size(test, 48);
        test.set_padding(0);
        auto& check = action(test, testable ? "Test input" : "Validate", [this, &e, prepare, testable, c, port] {
            if (!prepare()) return;
            if (!testable)
                e.message = "Settings valid · no live test";
            else {
                Input probe = c ? *c : Input{199, Protocol::ubx, Transport::tcp, e.host, *port->value()};
                e.testing = vesselData.test(probe);
                if (!e.testing) e.message = "Cannot test this input";
            }
            ui.invalidate();
        });
        test.set_size(check, area.compact ? 110 : 165);
        test.add<Illustration>([this, &e, gated, testable, c](Painter& p, Rect b, const Theme& t) {
            p.text(label(e.testing ? describe(vesselData.probe())
                         : gated   ? "Setup only"
                         : testable && c && c->transport == Transport::serial && !c->portOrBaud
                             ? "Scan baud rates"
                         : testable ? "5 seconds · bytes only"
                                    : "Validation only",
                         p.language()),
                   middle(b), 15, t.muted, Align::center, false, b.width - 6);
        });
        auto review = [this, &e, prepare, i](bool active) {
            if (!prepare()) return;
            e.activating = active;
            e.pending = e.draft;
            enable(e.pending, i, active);
            reviewConnections();
        };
        auto& actions = form.add<Row>();
        actions.set_padding(0);
        action(actions, "Save for later", [review] { review(false); });
        if (!gated)
            action(
                actions, liveSession ? "Save & connect" : "Enable for live use", [review] { review(true); },
                Style::primary);
    }
    ui.add<Illustration>([&e, title](Painter& p, Rect b, const Theme& t) {
          line(p, b, t, label(title, p.language()), e.message, !e.message.empty());
      }).set_bounds({108, frame.y, frame.width - 110, 60});
    form.scroll_to(e.offset);
    ui.add<Keyboard>();
}
} // namespace helm
