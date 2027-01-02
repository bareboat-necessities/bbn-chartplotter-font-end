/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// The Status page. One row for each thing the helm depends on, with the way to fix it.
#include "ui/status.hpp"
#include "ui/connections/instruments.hpp"
#ifndef CHART_API_CHART_CAMERA_ONLY
#include "chart/tools.hpp"
#endif

#include <uwd/layout/scroll_view.hpp>

#include <format>

namespace helm {
using namespace uwd;
using enum Level;
using vessel::Device;

namespace {
constexpr double roomLow = 1e9, roomCritical = 1e8; // Bytes

// Chart producers write 20261217.
std::string dateText(std::string text) {
    if (text.size() == 8 && text.find_first_not_of("0123456789") == text.npos)
        text = text.substr(0, 4) + "-" + text.substr(4, 2) + "-" + text.substr(6);
    return text;
}

std::string joined(std::string a, const std::string& b) {
    if (a.empty()) return b;
    return b.empty() ? a : a + " · " + b;
}
} // namespace

bool Helm::fullPage(Panel panel) {
    return panel == Panel::instruments || panel == Panel::connections || panel == Panel::status ||
           panel == Panel::settings || panel == Panel::about || panel == Panel::search || panel == Panel::details;
}

// An engine tool that is already open would hide or block the next one.
std::string Helm::chartTaskOpen() const {
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (!tools) return {};
    if (tools->mob.active()) return tr("Dismiss MOB first");
    if (tools->planner.open()) return tr("Close the route first");
    if (tools->ruler.open()) return tr("Close the ruler first");
#endif
    return {};
}

Check Helm::sensorCheck(vessel::Device device) const {
    if (!boat::installed(device, model.equipment)) return {{off, tr("Not fitted"), {}, tr("Switched off at start")}};
    const auto now = vessel::Clock::now();
    const auto r = boat::summary(device, sensors, model, now, boat::aisCount(trafficLayer.contacts));
    const auto source = r.receiver || r.available ? r.source : tr(r.source);
    // With a reading the age comes first. A narrow row cuts the end of the line.
    Check check{{r.available ? ok : r.receiver ? warning : Level::unknown, tr(r.value), {},
                 r.available ? joined(tr(r.age), source) : joined(source, tr(r.age))},
                tr("Receivers")};
    if (device == Device::gnss) {
        // The strip and this row must never disagree about the position.
        auto gps = gpsNotice();
        check.state.level = gps.level;
        check.state.title = gps.title;
        check.state.suffix = gps.suffix;
    } else if (model.replay || !model.gps) {
        if (r.available) check.state.level = info;
    }
    if (model.replay) check.action = tr("Replay");
    return check;
}

Check Helm::radarCheck() const {
    if (!scope) return {{off, tr("Not fitted"), {}, tr("Switched off at start")}};
    Check check{{}, tr("Open")};
    auto& s = check.state;
    const auto& chosen = scope->selection;
    if (chosen.root.empty()) {
        s = {Level::unknown, tr("Not connected"), {}, tr("Simulated only")};
        return check;
    }
    const auto it = scanners.find(chosen.root + "/" + chosen.id);
    const auto status = it == scanners.end() ? radar::Monitoring::connecting : it->second.status;
    s.detail = chosen.id;
    switch (status) {
    case radar::Monitoring::live: s.level = ok, s.title = tr("Connected"); break;
    case radar::Monitoring::lost: s.level = failure, s.title = tr("Connection lost"); break;
    case radar::Monitoring::excluded: s.level = off, s.title = tr("Not monitored"); break;
    default: s.level = Level::unknown, s.title = liveSession ? tr("Connecting") : tr("Unknown");
    }
    return check;
}

Check Helm::pilotCheck() const {
    if (!model.equipment.autopilot) return {{off, tr("Not fitted"), {}, tr("Switched off at start")}};
    Check check{{}, tr("Open")};
    auto& s = check.state;
    if (!liveSession || model.replay) {
        s = {info, tr("Simulated"), {}, tr("No steering output")};
    } else if (!steering.configured()) {
        s = {off, tr("Not set up"), {}, tr("No pilot server")};
    } else if (steering.selected().empty()) {
        s = {Level::unknown, tr("Not selected"), {}, tr("Select pilot")};
    } else if (steering.state && steering.state->fresh(pilot::Clock::now())) {
        const auto& pilot = *steering.state;
        s = {ok, pilot.engaged ? tr("Engaged") : tr("Standby"), {},
             joined(tr("{} ago", ageText(pilot::Clock::now() - pilot.received)), steering.selected())};
        if (pilot.engaged && pilot.degrees) s.suffix = std::format("{:03.0f}°", *pilot.degrees);
    } else {
        s = {Level::unknown, tr("Unknown"), {}, joined(steering.selected(), steering.message)};
    }
    return check;
}

Check Helm::chartCheck() const {
    Check check{chartNotice()};
    const auto& chart = chartWatch.status();
    auto& s = check.state;
    if (chart.coverage == charts::Coverage::detailed && !chart.name.empty()) {
        s.detail = chart.edition.empty() ? "" : tr("Edition {}", chart.edition);
        if (!chart.update.empty() && chart.update != "0") s.detail += "." + chart.update;
        s.detail = joined(s.detail, chart.issued.empty() ? "" : tr("Issued {}", dateText(chart.issued)));
        if (chart.basic) s.detail = joined(tr("Simplified symbols"), s.detail);
    }
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (!tools) return check;
    if (const auto n = tools->library.installed; n && *n)
        s.detail = joined(s.detail, *n == 1 ? tr("1 chart pack") : tr("{} chart packs", std::to_string(*n)));
    check.action = tr("Manage");
    if (const auto busy = chartTaskOpen(); !busy.empty()) {
        check.enabled = false;
        s.detail = busy;
    }
#endif
    return check;
}

Check Helm::forecastCheck() const {
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (tools) {
        Check check{{off, tr("None loaded")}, tr("Open")};
        auto& s = check.state;
        const auto weather = engine->weather().state();
        const auto now = std::chrono::system_clock::now();
        if (weather.loading) {
            s = {info, tr("Loading")};
        } else if (weather.inventory) {
            const bool dated = weather.run.reference.time_since_epoch().count() > 0;
            const auto age = now - weather.run.reference;
            const bool over = weather.times.empty() || weather.times.back() < now;
            s = {!dated || over || age > std::chrono::hours(24) ? warning : ok,
                 over ? tr("Forecast is over") : tr("Loaded"), {},
                 joined(dated ? tr("{} old", ageText(age)) : tr("Age unknown"),
                        weather.inventory->path.filename().string())};
        } else if (!weather.diagnostic.empty()) {
            s = {failure, tr("Failed"), {}, weather.diagnostic};
        }
        auto busy = chartTaskOpen();
        if (tools->packs.open()) busy = tr("Close the chart manager first");
        if (!busy.empty()) {
            check.enabled = false;
            s.detail = busy;
        }
        return check;
    }
#endif
    return {{Level::unknown, tr("Unavailable"), {}, tr("Needs the full chart")}};
}

Check Helm::recordingCheck() const {
    const auto status = vesselData.playback();
    if (model.replay) return {{off, tr("Off"), {}, tr("This is a voyage replay")}, tr("Replay")};
    Check check{{off, tr("Off"), {}, tr("Nothing is saved")}};
    if (status.error) {
        check.state = {failure, tr("Failed"), {}, recording.filename().string()};
    } else if (status.recording) {
        check.state = {ok, tr("Recording"), {}, recording.filename().string()};
    } else if (!recordingProblem.empty()) {
        check.state = {failure, tr("Failed"), {}, recordingProblem};
    }
    if (!liveSession) {
        if (!status.recording) check.state.detail = tr("Demonstration data is not recorded");
        return check;
    }
    check.action = status.recording ? tr("Stop") : tr("Start");
    check.enabled = !status.pending;
    return check;
}

Check Helm::storageCheck() const {
    // Each of these can be on a drive of its own. The fullest one counts.
    std::vector<std::pair<std::string, std::filesystem::path>> places{{tr("Recordings"), preference.parent_path()}};
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (tools) {
        places.emplace_back(tr("Routes and chart cache"), tools->cache);
        if (const auto packs = engine->options().snapshot().storage.packDirectory; !packs.empty())
            places.emplace_back(tr("Chart packs"), packs);
    }
#endif
    Check check;
    auto& s = check.state;
    std::optional<double> least, most;
    for (const auto& [name, place] : places) {
        std::error_code error;
        const auto room = double(std::filesystem::space(place.empty() ? "." : place, error).available);
        if (error) {
            s = {Level::unknown, tr("Unknown"), {}, name + ": " + tr("Cannot read the free space")};
            least.reset();
            break;
        }
        most = std::max(room, most.value_or(room));
        if (least && room >= *least) continue;
        least = room;
        s = {room < roomCritical ? failure : room < roomLow ? warning : ok, tr("{} free", sizeText(room)), {}, name};
    }
    if (least == most) s.detail = tr("Charts, routes and recordings");
    if (model.mobWarning != MobWarning::none)
        s = {failure, model.mobWarning == MobWarning::unsaved ? tr("MOB mark not saved") : tr("Old MOB may return"),
             {}, s.title};
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (tools) {
        check.action = tr("Charts");
        check.enabled = chartTaskOpen().empty();
    }
#endif
    return check;
}

Check Helm::soundCheck() const {
    Check check{{Level::unknown, tr("Not tested"), {}, tr("Tap Test")}, tr("Test")};
    if (!played) return check;
    const auto age = ageText(alarms::Clock::now() - played->at);
    check.state = played->worked ? Notice{ok, tr("Tone played"), {}, tr("{} ago. Volume is not measured", age)}
                                 : Notice{failure, tr("Sound failed"), {}, tr("{} ago. Check the speaker", age)};
    return check;
}

void Helm::toggleRecording() {
    // The recorder answers a moment later. A double tap must not ask twice.
    const auto tapped = gpsd::Clock::now();
    if (tapped - std::exchange(recordingAsked, tapped) < std::chrono::milliseconds(700)) return;
    if (vesselData.playback().pending) return;
    recordingProblem.clear();
    if (vesselData.playback().recording) {
        recording.clear();
        recordingPart = 0;
        vesselData.record({});
        return;
    }
    const auto folder = preference.parent_path() / "voyages";
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error) {
        recordingProblem = error.message();
        return;
    }
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    recording = folder / std::format("voyage-{:%Y%m%d-%H%M%S}.jsonl", now);
    recordingPart = 1; // A reconnect continues in a file of its own.
    if (vesselData.record(recording)) return;
    recordingProblem = tr("No live data to record");
    recording.clear();
    recordingPart = 0;
}

// Show the chart manager and come back here when it closes.
void Helm::manageCharts([[maybe_unused]] ChartTask task) {
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (!tools || !chartTaskOpen().empty()) return;
    auto back = trailFromHere();
    show(Page::chart); // The manager works nowhere else.
    if (task == ChartTask::updates) tools->packs.showUpdates();
    else if (task == ChartTask::import) tools->packs.showImport();
    else tools->packs.show();
    packsTrail = std::move(back);
    ui.invalidate();
#endif
}

void Helm::addStatusPage() {
    const auto frame = area.body;
    const bool wide = frame.width >= 640;
    ui.add<Illustration>([](Painter& p, Rect b, const Theme& t) { p.box(b, 0, t.background); }).set_bounds(frame);
    ui.add<HelmButton>("Back", backTitle(tr("Status")), [this] { leave(); })
        .set_bounds({0, frame.y + 4, frame.width - 140, 50});
    auto& settings = ui.add<Button>(tr("Settings"));
    settings.set_bounds({frame.width - 136, frame.y + 5, 128, 48});
    settings.on_tap = [this] { visit(Panel::settings); };
    auto& list = ui.add<ScrollView>();
    list.set_gap(4);
    list.set_padding(0);
    list.set_bounds({8, frame.y + 58, frame.width - 16, frame.height - 62});
    pageList = &list;
    listPanel = Panel::status;

    const auto add = [&](std::string name, std::function<Check()> read, std::function<void()> fix) {
        auto& row = list.add<Row>();
        row.set_padding(0);
        row.set_gap(6);
        list.set_size(row, wide ? 56 : 66);
        row.set_grow(row.add<CheckRow>(name, read, wide));
        const auto check = read();
        if (check.action.empty()) return;
        auto& button = row.add<Button>(check.action);
        row.set_size(button, wide ? 132 : 104);
        button.set_enabled(check.enabled);
        button.on_tap = [this, fix = std::move(fix)] {
            fix();
            ui.invalidate();
        };
        // The label and its state follow the row, without a rebuild under a finger.
        checkUpdates.push_back([&button, read, shown = check.action, enabled = check.enabled]() mutable {
            const auto next = read();
            if (next.action != shown) button.set_text(shown = next.action);
            if (next.enabled != enabled) button.set_enabled(enabled = next.enabled);
        });
    };
    const auto connect = [this](Device device) {
        return [this, device] {
            if (model.replay) return visit(Panel::playback);
            visit(Panel::connections);
            openDevice(device);
            editor.history.clear(); // Back returns here, not to the list of devices.
        };
    };
    add(tr("GNSS"), [this] { return sensorCheck(Device::gnss); }, connect(Device::gnss));
    add(tr("Heading"), [this] { return sensorCheck(Device::heading); }, connect(Device::heading));
    add(tr("Depth sounder"), [this] { return sensorCheck(Device::depth); }, connect(Device::depth));
    add(tr("Wind"), [this] { return sensorCheck(Device::wind); }, connect(Device::wind));
    add(tr("AIS"), [this] { return sensorCheck(Device::ais); }, connect(Device::ais));
    add(tr("Radar"), [this] { return radarCheck(); }, [this] { show(Page::radar); });
    add(tr("Autopilot"), [this] { return pilotCheck(); }, [this] { visit(Panel::pilot); });
    add(tr("Charts"), [this] { return chartCheck(); }, [this] { manageCharts(); });
    add(tr("Forecast"), [this] { return forecastCheck(); }, [this] {
#ifndef CHART_API_CHART_CAMERA_ONLY
        auto back = trailFromHere();
        show(Page::chart);
        openForecast();
        if (model.panel == Panel::forecast) trail = std::move(back);
#endif
    });
    add(tr("Recording"), [this] { return recordingCheck(); }, [this] {
        if (model.replay) visit(Panel::playback);
        else toggleRecording();
    });
    add(tr("Storage"), [this] { return storageCheck(); }, [this] { manageCharts(); });
    add(tr("Alarm sound"), [this] { return soundCheck(); }, [this] { alarmService.test(); });
    list.scroll_to(scrolled[Panel::status]);
}

// Panels that open from another page return to it --------------------------

std::vector<Helm::Place> Helm::trailFromHere() const {
    auto path = trail;
    path.push_back({model.page, model.panel});
    return path;
}

void Helm::visit(Panel panel) {
    auto path = trailFromHere();
    open(panel);
    if (model.panel == panel) trail = std::move(path);
}

void Helm::leave(Panel otherwise) {
    auto path = std::exchange(trail, {});
    if (path.empty()) return open(otherwise);
    const auto back = path.back();
    path.pop_back();
    const auto offset = scrolled[back.panel];
    if (back.page != model.page) show(back.page);
    open(back.panel);
    scrolled[back.panel] = offset; // The page shows the same rows again.
    trail = std::move(path);
}
} // namespace helm
