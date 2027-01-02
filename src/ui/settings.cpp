/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// The Settings page. One row for each setting, with its value now.
#include "ui/status.hpp"
#include "ui/connections/instruments.hpp"
#ifndef CHART_API_CHART_CAMERA_ONLY
#include "chart/tools.hpp"
#endif

#include <uwd/controls/choices.hpp>
#include <uwd/layout/scroll_view.hpp>

#include <algorithm>
#include <array>
#include <format>

#ifndef HELM_VERSION
#define HELM_VERSION "development"
#endif

namespace helm {
using namespace uwd;
using enum Level;

namespace {
constexpr std::array symbolScales{1., 1.5, 2.};

// A name above a text that wraps.
class FactRow final : public Widget {
  public:
    FactRow(std::string name, std::string text, Level level)
        : name(std::move(name)), text(std::move(text)), level(level) {
        set_touch_enabled(false);
    }

  private:
    std::string name, text;
    Level level;
    void draw(Frame& frame) override {
        auto& p = frame.paint;
        const auto& t = frame.theme;
        const auto b = bounds();
        frame.readout(name + ": " + text);
        p.box(b, 7, t.panel, level >= warning ? ink(level, t) : Color{}, 1);
        float x = b.x + 14, y = b.y + 18;
        p.text(elide(p, name, 17, true, b.width - 22), {x, y}, 17, t.text, Align::left, true);
        y += 24;
        const auto color = level >= warning ? ink(level, t) : t.blue;
        if (level >= warning) {
            mark(p, level, {x + 7, y}, 7, t);
            x += 21;
        }
        std::string_view rest = text;
        while (!rest.empty()) {
            // Between words or folders if possible.
            std::size_t end = 0, space = 0;
            while (end < rest.size()) {
                auto next = end + 1;
                while (next < rest.size() && (static_cast<unsigned char>(rest[next]) & 0xc0) == 0x80) ++next;
                if (end && p.measure(std::string(rest.substr(0, next)), 15, true) > b.right() - 8 - x) break;
                if (std::string_view(" /\\").find(rest[end]) != std::string_view::npos) space = end;
                end = next;
            }
            if (end < rest.size() && space) end = space + 1;
            p.text(std::string(rest.substr(0, end)), {x, y}, 15, color, Align::left, true);
            rest.remove_prefix(end);
            y += 20;
        }
    }
};

// The name of a setting above its value. With an action the whole row opens it.
class SettingRow final : public Control {
  public:
    SettingRow(std::string name, std::function<Notice()> read, std::function<void()> open)
        : name(std::move(name)), read(std::move(read)) {
        on_tap = std::move(open);
    }
    bool focusable() const override { return on_tap && Control::focusable(); }

  private:
    std::string name;
    std::function<Notice()> read;
    bool on_gesture(const Gesture& gesture) override { return on_tap && Control::on_gesture(gesture); }
    void draw(Frame& frame) override {
        auto& p = frame.paint;
        const auto& t = frame.theme;
        const auto state = read();
        const auto value = state.title + (state.suffix.empty() ? "" : " " + state.suffix);
        frame.readout(name + ": " + state.text());
        const auto b = bounds();
        const bool alert = state.level >= warning, marked = alert || state.level == unknown;
        p.box(b, 7, t.panel, alert ? ink(state.level, t) : Color{}, 1);
        const float fade = enabled() ? 1.f : .5f;
        float x = b.x + 14, y = middle(b).y + 13;
        const float end = b.right() - (on_tap ? 34 : 8);
        p.text(elide(p, name, 17, true, end - x), {x, middle(b).y - 11}, 17, t.text.with_opacity(fade),
               Align::left, true);
        if (marked) {
            mark(p, state.level, {x + 7, y}, 7, t);
            x += 21;
        }
        const auto shown = elide(p, value, 15, true, end - x);
        p.text(shown, {x, y}, 15, (marked ? ink(state.level, t) : t.blue).with_opacity(fade), Align::left, true);
        x += p.measure(shown, 15, true) + (shown.empty() ? 0 : 10);
        if (!state.detail.empty() && end - x > 30)
            p.text(elide(p, state.detail, 14, false, end - x), {x, y}, 14, t.muted, Align::left);
        if (on_tap) {
            const float cx = b.right() - 18, cy = middle(b).y;
            p.line({cx - 4, cy - 7}, {cx + 3, cy}, 2, t.muted.with_opacity(fade));
            p.line({cx - 4, cy + 7}, {cx + 3, cy}, 2, t.muted.with_opacity(fade));
        }
        if (pressed() || hovered()) p.box(b, 7, t.text.with_opacity(pressed() ? .2f : .06f));
        draw_focus(frame, b.inset(1), 7);
    }
};

std::string plural(size_t n, std::string_view one, std::string_view many) {
    return n == 1 ? tr(one) : tr(many, std::to_string(n));
}
} // namespace

// Changes -------------------------------------------------------------------

#ifndef CHART_API_CHART_CAMERA_ONLY
// Another program may have changed the shared profile since it was read. An edit
// that cannot be saved stays in use, and goes with the next one that can.
void Helm::saveProfile(std::function<void(nlohmann::json&)> change) {
    change(profile->data);
    unsaved.push_back(std::move(change));
    try {
        auto latest = chart::setup::Profile::read(profile->file);
        for (const auto& edit : unsaved) edit(latest.data);
        latest.save(latest.file);
        *profile = std::move(latest);
        unsaved.clear();
        settingsNote.clear();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Cannot save settings: %s\n", error.what());
        settingsNote = tr("Not saved. It lasts until you close the app");
    }
    applyUnits(readUnits(profile->data.at("units")));
    applyBoat();
}

void Helm::applyBoat() {
    const auto hull = profile->vessel();
    auto vessel = vesselGeometry(); // The antenna belongs to its receiver.
    vessel.lengthMeters = hull.lengthMeters;
    vessel.beamMeters = hull.beamMeters;
    vessel.draftMeters = hull.draftMeters;
    vessel.airDraftMeters = hull.airDraftMeters;
    engine->navigation().setVessel(vessel).value();
    if (tools) tools->adopt(*profile);
}

void Helm::allowDownloads(bool on) {
    auto options = engine->options().snapshot();
    options.network.offline = !on;
    options.network.packsOnly = on;
    if (const auto applied = engine->options().apply(options); !applied) {
        settingsNote = applied.error().message;
        return;
    }
    if (tools) tools->packs.setOffline(!on);
    if (!profile) {
        settingsNote = tr("Not saved. It lasts until you close the app");
        return;
    }
    saveProfile([on](nlohmann::json& data) {
        auto& mode = data.at("network").at("mode");
        if (!on) mode = "offline";
        else if (mode == "offline") mode = "packs-only";
    });
}

// The setup wizard has changed the profile.
void Helm::reloadProfile() {
    if (!profile) return;
    const auto before = profile->data;
    try {
        *profile = chart::setup::Profile::read(profile->file);
    } catch (const std::exception& error) {
        settingsNote = error.what();
        return;
    }
    for (const auto& edit : unsaved) edit(profile->data);
    if (profile->data == before) return;
    applyUnits(readUnits(profile->data.at("units")));
    applyBoat();
    auto options = engine->options().snapshot();
    options.network.offline = profile->data.at("network").at("mode") == "offline";
    options.network.packsOnly = !options.network.offline;
    (void)engine->options().apply(options);
    if (tools) {
        tools->packs.setOffline(options.network.offline);
        tools->readLibrary(*engine);
    }
    const auto differs = [&](const char* section, const char* key) {
        return before.at(section).value(key, "") != profile->data.at(section).value(key, "");
    };
    if (unsaved.empty()) settingsNote.clear();
    if (differs("appearance", "language") || differs("storage", "packDirectory"))
        settingsNote = tr("Restart to use the new language or chart folder");
}
#endif

void Helm::applyUnits(const Units& next) {
    if (next == units()) return;
    setUnits(next);
    (void)engine->options().set(&chart::EngineOptions::display, [&] {
        auto display = engine->options().snapshot().display;
        display.soundingUnits = next.depth;
        return display;
    }());
    chartsChanged = true;
    nextTraffic = {};
    ui.invalidate();
}

void Helm::changeUnits(std::function<void(Units&)> change) {
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (profile)
        return saveProfile([change = std::move(change)](nlohmann::json& data) {
            auto next = readUnits(data.at("units"));
            change(next);
            writeUnits(data.at("units"), next);
        });
#endif
    auto next = units();
    change(next);
    applyUnits(next);
    own.units = next;
    settingsNote = own.save(ownFile) ? "" : tr("Not saved. It lasts until you close the app");
}

void Helm::resizeSymbols(double scale) {
    auto display = engine->options().snapshot().display;
    display.symbolScale = scale > 1 ? std::optional{scale} : std::nullopt;
    if (const auto applied = engine->options().set(&chart::EngineOptions::display, display); !applied) {
        settingsNote = applied.error().message;
        return;
    }
    own.symbolScale = scale;
    settingsNote = own.save(ownFile) ? "" : tr("Not saved. It lasts until you close the app");
}

void Helm::showSoundings(bool on) {
    auto display = engine->options().snapshot().display;
    display.soundings = on;
    if (!engine->options().set(&chart::EngineOptions::display, display) && vulkan) return;
    model.soundings = on;
}

// The page --------------------------------------------------------------------

void Helm::addSettings() {
    const auto frame = area.body;
    const bool wide = frame.width >= 640;
    ui.add<Illustration>([](Painter& p, Rect b, const Theme& t) { p.box(b, 0, t.background); }).set_bounds(frame);
    const float title = wide ? 190 : 180;
    ui.add<HelmButton>("Back", backTitle(tr("Settings")), [this] { leave(); })
        .set_bounds({0, frame.y + 4, title, 50});
    ui.add<Illustration>([this](Painter& p, Rect b, const Theme& t) {
          if (!settingsNote.empty()) noticeLine(p, {warning, settingsNote}, b, 15, t);
      }).set_bounds({title + 4, frame.y + 4, frame.width - title - 12, 50});

    const float rail = wide ? 148 : 0;
    auto& list = ui.add<ScrollView>();
    list.set_gap(4);
    list.set_padding(0);
    list.set_bounds({8 + rail, frame.y + 58, frame.width - 16 - rail, frame.height - 62});
    pageList = &list;
    listPanel = Panel::settings;
    std::vector<std::pair<std::string, const Widget*>> sections;
    const auto section = [&](std::string_view english) {
        auto name = tr(english);
        auto& heading = list.add<Illustration>([name](Painter& p, Rect b, const Theme& t) {
            p.text(name, {b.x + 6, b.bottom() - 15}, 16, t.blue, Align::left, true, b.width - 12);
        });
        list.set_size(heading, sections.empty() ? 28 : 40);
        sections.emplace_back(name, &heading);
    };

    constexpr float height = 58;
    const float side = wide ? 176 : 138;
    const auto link = [&](std::string_view name, std::function<Notice()> read, std::function<void()> open) -> Control& {
        auto& row = list.add<SettingRow>(tr(name), std::move(read), std::move(open));
        list.set_size(row, height);
        return row;
    };
    const auto split = [&](std::string_view name, std::function<Notice()> read) -> Row& {
        auto& row = list.add<Row>();
        row.set_padding(0);
        row.set_gap(6);
        list.set_size(row, height);
        row.set_grow(row.add<SettingRow>(tr(name), std::move(read), nullptr));
        return row;
    };
    const auto changed = [this] { ui.invalidate(); };
    const auto toggle = [&](std::string_view name, std::function<Notice()> read, std::function<bool()> get,
                            std::function<void(bool)> set) {
        auto& row = split(name, std::move(read));
        const auto word = [](bool on) { return tr(on ? "On" : "Off"); };
        auto& control = row.add<Switch>(word(get()), get());
        row.set_size(control, wide ? 110 : 104);
        control.on_change = [set, changed](bool on) { set(on); changed(); };
        checkUpdates.push_back([&control, get, word, shown = get()]() mutable {
            if (const bool now = get(); now != shown || control.checked() != now) {
                control.set_checked(shown = now);
                control.set_text(word(now));
            }
        });
    };
    const auto choice = [&](std::string_view name, std::function<Notice()> read, std::vector<std::string> words,
                            std::function<size_t()> get, std::function<void(size_t)> set) {
        auto& row = split(name, std::move(read));
        auto& control = row.add<Dropdown>(std::vector<Label>(words.begin(), words.end()), get());
        row.set_size(control, side);
        control.on_change = [set, changed](size_t option) { set(option); changed(); };
        checkUpdates.push_back([&control, get] {
            if (control.selection() != get()) control.select(get());
        });
    };
    const auto action = [&](std::string_view name, std::function<Check()> read, std::function<void()> run) {
        auto& row = split(name, [read] { return read().state; });
        const auto check = read();
        if (check.action.empty()) return;
        auto& control = row.add<Button>(check.action);
        row.set_size(control, side);
        control.set_enabled(check.enabled);
        control.on_tap = [run = std::move(run), changed] { run(); changed(); };
        checkUpdates.push_back([&control, read, shown = check.action, enabled = check.enabled]() mutable {
            const auto next = read();
            if (next.action != shown) control.set_text(shown = next.action);
            if (next.enabled != enabled) control.set_enabled(enabled = next.enabled);
        });
    };
    const auto plain = [](std::string value, std::string detail = {}) { return Notice{ok, std::move(value), {}, std::move(detail)}; };

    section("Charts");
#ifndef CHART_API_CHART_CAMERA_ONLY
    // The chart manager cannot open over a route, the ruler or MOB.
    const auto manager = [&](Control& row) {
        checkUpdates.push_back([this, &row, enabled = true]() mutable {
            if (const bool now = chartTaskOpen().empty(); now != enabled) row.set_enabled(enabled = now);
        });
    };
    const auto ready = [this](Notice state) {
        if (const auto busy = chartTaskOpen(); !busy.empty()) state.detail = busy;
        return state;
    };
    if (tools) {
        manager(link("Manage charts", [this, ready] {
            const auto& library = tools->library;
            if (!library.installed)
                return ready({library.reading ? info : Level::unknown, library.reading ? tr("Reading") : tr("Unknown")});
            if (!*library.installed) return ready({warning, tr("No chart packs installed")});
            Notice state{ok, plural(*library.installed, "1 chart pack", "{} chart packs")};
            if (library.outdated) state.detail = plural(library.outdated, "1 outdated", "{} outdated");
            if (library.expired)
                state.detail += (state.detail.empty() ? "" : " · ") + plural(library.expired, "1 expired", "{} expired");
            if (!state.detail.empty()) state.level = warning;
            return ready(state);
        }, [this] { manageCharts(); }));
        action("Chart updates", [this]() -> Check {
            using State = Tools::Updates::State;
            const auto& updates = tools->updates;
            if (engine->options().snapshot().network.offline && updates.state != State::checking)
                return {{warning, tr("Downloads are off"), {}, tr("Checking needs the internet")}, tr("Allow and check")};
            const auto age = tr("{} ago", ageText(gpsd::Clock::now() - updates.at));
            switch (updates.state) {
            case State::checking: {
                const auto part = updates.task ? updates.task->operation.progress() : 0;
                return {{info, tr("Checking"), part > 0 ? std::format("{:.0f}%", part * 100) : ""}, tr("Cancel")};
            }
            case State::known:
                if (!updates.count && tools->library.installed == 0)
                    return {{Level::off, tr("Nothing to update"), {}, age}, tr("Check")};
                if (!updates.count) return {{ok, tr("Up to date"), {}, age}, tr("Check")};
                return {{info, plural(updates.count, "1 update", "{} updates"), {}, sizeText(double(updates.bytes))},
                        tr("Update"), chartTaskOpen().empty()};
            case State::failed: return {{failure, tr("Check failed"), {}, updates.problem}, tr("Check")};
            case State::cancelled: return {{Level::unknown, tr("Cancelled")}, tr("Check")};
            default: return {{Level::unknown, tr("Not checked")}, tr("Check")};
            }
        }, [this] {
            auto& updates = tools->updates;
            if (updates.task) return updates.task->operation.cancel();
            if (const auto offline = [this] { return engine->options().snapshot().network.offline; }; offline()) {
                allowDownloads(true);
                if (offline()) return;
            } else if (updates.state == Tools::Updates::State::known && updates.count) {
                return manageCharts(ChartTask::updates);
            }
            tools->checkUpdates(*engine);
        });
        const auto allowed = [this] { return !engine->options().snapshot().network.offline; };
        toggle("Chart downloads", [allowed, plain] {
            return allowed() ? plain("", tr("Only when you ask")) : plain("", tr("Installed charts still work"));
        }, allowed, [this](bool on) { allowDownloads(on); });
        manager(link("Storage used", [this] {
            const auto& library = tools->library;
            auto state = storageCheck().state;
            if (model.mobWarning != MobWarning::none) return state;
            state.detail = state.title;
            state.title = library.installed ? tr("{} charts", sizeText(double(library.bytes))) : tr("Unknown");
            if (library.cache) state.title += " · " + tr("{} cache", sizeText(double(*library.cache)));
            return state;
        }, [this] { manageCharts(); }));
    }
#endif
    toggle("Soundings", [plain] { return plain("", tr("Spot depths on the chart")); },
           [this] { return model.soundings; }, [this](bool on) { showSoundings(on); });
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (tools)
        manager(link("Import from USB", [ready, plain] { return ready(plain("", tr("Chart packs on a drive"))); },
                     [this] { manageCharts(ChartTask::import); }));
#endif

    section("Display and units");
    std::vector<std::string> modes;
    for (const auto* name : modeNames) modes.push_back(tr(name));
    choice("Display mode", [plain] { return plain("", tr("Day, Dusk or Night")); }, modes,
           [this] { return size_t(model.mode); }, [this](size_t i) { setMode(static_cast<Mode>(i)); });
    const auto unit = [&](std::string_view name, std::string_view where, std::vector<std::string> words, auto field) {
        for (auto& word : words) word = tr(word);
        using Value = std::remove_reference_t<decltype(Units{}.*field)>;
        choice(name, [plain, where = tr(where)] { return plain("", where); }, std::move(words),
               [field] { return size_t(units().*field); }, [this, field](size_t i) {
                   changeUnits([=](Units& next) { next.*field = static_cast<Value>(i); });
               });
    };
    unit("Depths", "Chart, gauges and alarms", {"metres", "feet", "fathoms"}, &Units::depth);
    unit("Distance", "Routes, ruler and traffic", {"nautical miles", "kilometres", "miles"}, &Units::distance);
    unit("Speed", "Boat and wind", {"knots", "km/h", "mph"}, &Units::speed);
    unit("Boat dimensions", "Hull and clearances", {"metres", "feet"}, &Units::feet);
    if (vulkan)
        choice("Symbols and text", [plain] { return plain("", tr("Size on the chart")); },
               {tr("Standard"), tr("Large"), tr("Extra large")},
               [this] {
                   size_t i = 0;
                   while (i + 1 < symbolScales.size() && symbolScales[i + 1] <= own.symbolScale) ++i;
                   return i;
               },
               [this](size_t i) { resizeSymbols(symbolScales[i]); });
    link("Instruments", [this, plain] {
        return plain(plural(instrumentLayout.gauges.size(), "1 gauge", "{} gauges") + " · " +
                     plural(instrumentLayout.numbers.size(), "1 number", "{} numbers"));
    }, [this] { visit(Panel::instruments); });

    section("Boat");
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (profile) {
        const auto measure = [&](std::string_view name, const char* part, const char* key, double high, bool zero,
                                 std::string_view detail) {
            const auto value = [this, part, key]() -> std::optional<double> {
                const auto& data = profile->data.at(part);
                const auto it = data.find(key);
                return it != data.end() && it->is_number() ? std::optional{it->get<double>()} : std::nullopt;
            };
            link(name, [value, plain, detail = tr(detail)]() -> Notice {
                const auto metres = value();
                if (!metres) return {Level::unknown, tr("Not set"), {}, detail};
                return plain(lengthScale().limit(*metres), detail);
            }, [this, value, part, key, high, zero, title = tr(name)] {
                const auto scale = lengthScale();
                const auto now = value();
                enter({.title = title, .unit = scale.symbol,
                       .note = now ? tr("Now {}", scale.limit(*now)) : tr("Not set"),
                       .high = scale.show(high), .zero = zero, .without = now ? tr("Clear") : "",
                       .done = [this, part, key, scale](std::optional<double> next) {
                           saveProfile([=](nlohmann::json& data) {
                               if (next) data[part][key] = scale.store(*next);
                               else data[part].erase(key);
                           });
                       }});
            });
        };
        measure("Length", "vessel", "lengthMeters", 500, false, "Bow to stern");
        measure("Beam", "vessel", "beamMeters", 100, false, "Widest point");
        measure("Draft", "vessel", "draftMeters", 50, true, "Waterline to keel");
        measure("Air draft", "vessel", "airDraftMeters", 150, true, "Waterline to masthead");
        measure("Under-keel clearance", "routing", "underKeelClearanceMeters", 50, true, "Kept by routes");
        measure("Overhead clearance", "routing", "overheadClearanceMeters", 50, true, "Kept under bridges");
    }
#endif
    const auto connect = [this](ConnectionEditor::Page page) {
        return [this, page] {
            visit(Panel::connections);
            if (page != ConnectionEditor::Page::instruments) editor.visit(page);
            editor.history.clear(); // Back returns here.
        };
    };
    link("Antenna position", [this, plain]() -> Notice {
        const auto set = std::ranges::count_if(sensors.antennas, [](const auto& item) { return item.second != vessel::Antenna{}; });
        if (!set) return {Level::unknown, tr("Not set"), {}, tr("The fix counts as mid-ship")};
        return plain(plural(size_t(set), "1 receiver", "{} receivers"));
    }, connect(ConnectionEditor::Page::antennas));

    section("Devices");
    link("Connections", [this, plain]() -> Notice {
        const auto inputs = size_t(std::ranges::count_if(sensors.inputs, &std::ranges::range_value_t<decltype(sensors.inputs)>::enabled)) +
                            (sensors.gpsd != "off") + sensors.remoteEnabled;
        if (!inputs) return {warning, tr("All off")};
        return plain(plural(inputs, "1 in use", "{} in use"), liveSession ? "" : tr("Live hardware is off in this session."));
    }, connect(ConnectionEditor::Page::devices));
    link("Preferred sources", [this, plain] {
        size_t chosen = 0;
        for (const auto& item : boat::instruments)
            chosen += boat::selectable(item.device) && sensors.preferred[item.device] != 0;
        return plain(chosen ? plural(chosen, "1 chosen", "{} chosen") : tr("Automatic"), tr("Live boat data"));
    }, connect(ConnectionEditor::Page::instruments));
    if (scope) link("Radar", [this] { return radarCheck().state; }, [this] { show(Page::radar); });
    if (model.equipment.autopilot)
        link("Autopilot", [this] { return pilotCheck().state; }, [this] { visit(Panel::pilot); });

    section("Alarms");
    link("Alarm limits", [this, plain] {
        const auto limits = limitEditor.saved.effective(limitEditor.overrides).values;
        using alarms::Limits;
        const auto depth = limits[Limits::depth];
        return plain("CPA " + distanceScale().limit(limits[Limits::cpa]) + " · " +
                     (depth > 0 ? tr("Shallow {}", depthScale().limit(depth)) : tr("Shallow off")));
    }, [this] { visit(Panel::limits); });
    action("Sound test", [this] { return soundCheck(); }, [this] { alarmService.test(); });

    section("System");
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (canSetup)
        manager(link("Setup wizard", [ready, plain] {
            return ready(plain("", tr("Language and folders need a restart")));
        }, [this] { requestSetup(); }));
#endif
    action("Voyage recording", [this] { return recordingCheck(); }, [this] {
        if (model.replay) visit(Panel::playback);
        else toggleRecording();
    });
    link("Version", [plain] { return plain(HELM_VERSION); }, nullptr);
    link("About", [plain] { return plain("", tr("License, folders and safety")); }, [this] { visit(Panel::about); });

    if (wide) {
        const float step = (frame.height - 62) / float(sections.size());
        for (size_t i = 0; i < sections.size(); ++i) {
            const auto& [name, heading] = sections[i];
            ui.add<HelmButton>(tr("Go to {}", name), [name](Painter& p, Rect b, const Theme& t) {
                  p.box(b, 7, t.face);
                  p.text(name, {b.x + 12, middle(b).y}, 16, t.text, Align::left, false, b.width - 18);
              }, [&list, heading] { list.scroll_to(list.offset() + heading->bounds().y - list.bounds().y); })
                .set_bounds({8, frame.y + 58 + step * float(i), rail - 8, step - 4});
        }
    }
    list.scroll_to(scrolled[Panel::settings]);
}

void Helm::addAbout() {
    const auto frame = area.body;
    ui.add<Illustration>([](Painter& p, Rect b, const Theme& t) { p.box(b, 0, t.background); }).set_bounds(frame);
    ui.add<HelmButton>("Back", backTitle(tr("About")), [this] { leave(); })
        .set_bounds({0, frame.y + 4, frame.width, 50});
    auto& list = ui.add<ScrollView>();
    list.set_gap(4);
    list.set_padding(0);
    list.set_bounds({8, frame.y + 58, frame.width - 16, frame.height - 62});
    pageList = &list;
    listPanel = Panel::about;
    const auto add = [&](std::string_view name, std::string text, Level level = ok) {
        // Nobody can complete a cut path or warning from memory. Give it the lines it needs.
        const auto letters = std::ranges::count_if(text, [](unsigned char c) { return (c & 0xc0) != 0x80; });
        const int lines = 1 + int(float(letters) * 10 / (frame.width - 60));
        auto& row = list.add<FactRow>(tr(name), std::move(text), level);
        list.set_size(row, 38 + 20.f * float(lines));
    };
    add("Safety", tr("Experimental. Not for navigation or emergencies"), warning);
    add("Version", "BBN Chartplotter Front End " HELM_VERSION);
    add("License", "GPL-3.0 · © 2026–2027 Mikhail Grushinskiy");
    add("Source code", "github.com/bareboat-necessities/bbn-chartplotter-front-end");
    add("Settings folder", preference.empty() ? tr("None. Changes are not kept") : preference.parent_path().string());
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (profile) add("Shared setup", profile->file.string());
    if (tools) {
        const auto packs = engine->options().snapshot().storage.packDirectory;
        add("Chart folder", (packs.empty() ? tools->cache / "packs" : packs).string());
    }
#endif
    list.scroll_to(scrolled[Panel::about]);
}
} // namespace helm
