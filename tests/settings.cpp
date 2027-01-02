/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// The Settings page, used with a finger.
#include "fixture.hpp"
#include "app/launch.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <fstream>
#ifndef CHART_API_CHART_CAMERA_ONLY
#include <chart_api/chart/camera.hpp>
#endif
#ifdef HELM_CHART_CELL
#include "chart/tools.hpp"
void writeChartCell(const std::filesystem::path&, double longitude, double latitude);
namespace helm {
struct ObjectFixture {
    static const auto& lines(Helm& app) { return app.tools->objects.lines; }
    static auto& updates(Helm& app) { return app.tools->updates; }
};
}
#endif

namespace {
using namespace helm;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
namespace api = chart_api::chart;
using alarms::Limits;

constexpr std::pair<int, int> sizes[]{{800, 480}, {360, 640}};
constexpr std::string_view strip = "Status. ";

nlohmann::json read(const fs::path& file) { return nlohmann::json::parse(std::ifstream(file)); }

// Chart -> strip -> Settings
void openSettings(Fixture& f) {
    f.tap(f.text(strip));
    f.tap("Settings");
    CHECK(f.app.state().panel == Panel::settings);
}
// Back to where Settings was opened, and on to another page.
void leaveSettings(Fixture& f, SDL_Keycode page) {
    while (f.app.state().panel != Panel::none) f.tap("Back");
    f.key(page);
}
// The control at the end of the row.
void tapEnd(Fixture& f, std::string_view row) {
    const auto b = f.scrollTo(std::string(row) + ":").bounds();
    f.tap(uwd::Point{f.app.layout().body.width - 40, b.y + b.height / 2});
}
// Choose in the list that the row opens.
void choose(Fixture& f, std::string_view row, std::string_view option) {
    tapEnd(f, row);
    f.pick(option);
}

void everyRow(SDL_Window* window) {
    Fixture f{window};
    for (auto [w, h] : sizes) {
        f.resize(w, h);
        f.key(SDLK_1);
        openSettings(f);
        for (auto name : {"Soundings", "Display mode", "Depths", "Distance", "Speed", "Boat dimensions", "Instruments",
                          "Antenna position", "Connections", "Preferred sources", "Radar", "Autopilot", "Alarm limits",
                          "Sound test", "Voyage recording", "Version", "About"}) {
            const auto& row = f.scrollTo(std::string(name) + ":");
            CHECK(row.bounds().height >= 48 && row.bounds().x >= 0 && row.bounds().right() <= w);
            CHECK(f.find("MOB") && f.find("Back"));
        }
        if (w == 800) {
            f.tap("Go to Alarms");
            CHECK(f.starting("Alarm limits:")->bounds().bottom() <= h);
            f.tap("Go to Charts");
            CHECK(f.starting("Soundings:")->bounds().bottom() <= h);
        }

        // Each page leads back to the same place in the list.
        for (auto [name, panel] : {std::pair{"Instruments", Panel::instruments}, {"Connections", Panel::connections},
                                   {"Autopilot", Panel::pilot}, {"Alarm limits", Panel::limits}, {"About", Panel::about}}) {
            const auto label = std::string(name) + ":";
            const auto y = f.scrollTo(label).bounds().y;
            f.setting(name);
            CHECK(f.app.state().panel == panel && f.find("MOB"));
            f.key(SDLK_ESCAPE);
            CHECK(f.app.state().panel == Panel::settings && f.starting(label)->bounds().y == y);
        }
        f.setting("Alarm limits");
        f.tap("CPA");
        CHECK(f.app.state().panel == Panel::keypad && f.find("MOB"));
        f.tap("Back");
        CHECK(f.app.state().panel == Panel::limits);
        f.tap("Cancel");
        CHECK(f.app.state().panel == Panel::settings);
        f.tap("Back");
        CHECK(f.app.state().panel == Panel::status);
        f.tap("Back");
        CHECK(f.app.state().panel == Panel::none && f.app.state().page == Page::chart);
    }
    f.resize(800, 480);
}

// One choice changes every display, and never a stored value.
void units(SDL_Window* window) {
    Folder folder;
    const auto preference = folder.path / "mode";
    Limits stored;
    stored.values[Limits::depth] = 4;
    const auto limits = folder.path / "mode.alarms.json";
    CHECK(stored.save(limits));
    {
        Fixture f{window, {window, preference}};
        for (auto [w, h] : sizes) {
            f.resize(w, h);
            f.key(SDLK_1);
            CHECK(has(f.text("Depths in"), "metres") && has(f.text(strip), "Depths in metres"));
            openSettings(f);
            CHECK(has(f.scrollTo("Alarm limits:").readout(), "Shallow 4 m"));
            choose(f, "Depths", "feet");
            CHECK(f.app.state().panel == Panel::settings);
            CHECK(has(f.scrollTo("Alarm limits:").readout(), "Shallow 13.12 ft"));
            CHECK(Limits::load(limits)->values == stored.values);
            f.setting("Alarm limits");
            f.tap("Shallow depth");
            CHECK(f.app.state().panel == Panel::keypad);
            f.tap("Back");
            f.tap("Cancel");
            leaveSettings(f, SDLK_1);
            CHECK(has(f.text(strip), "Depths in feet"));
            f.key(SDLK_3);
            CHECK(f.text("DEPTH ") == "DEPTH 26.9 ft");
            f.key(SDLK_1);
            openSettings(f);
            choose(f, "Depths", "fathoms");
            CHECK(has(f.scrollTo("Alarm limits:").readout(), "Shallow 2.19 fm"));
            choose(f, "Speed", "km/h");
            choose(f, "Distance", "kilometres");
            CHECK(has(f.scrollTo("Alarm limits:").readout(), "CPA 0.93 km"));
            leaveSettings(f, SDLK_3);
            CHECK(f.text("DEPTH ") == "DEPTH 4.5 fm" && f.text("SOG ") == "SOG 11.9 km/h");
            f.key(SDLK_2); // The dials change as well.
            f.app.render();
            CHECK(std::ranges::any_of(f.app.controls().children(),
                                      [](const auto& child) { return child->readout() == "23.3 km/h"; }));
            f.key(SDLK_1);
            openSettings(f);
            choose(f, "Depths", h == 480 ? "metres" : "feet");
            choose(f, "Speed", "knots");
            choose(f, "Distance", "nautical miles");
            leaveSettings(f, SDLK_1);
        }
        CHECK(Limits::load(limits)->values == stored.values);
        f.resize(800, 480);
    }
    CHECK(read(folder.path / "mode.settings.json")["units"]["depth"] == "ft");
    {
        // The choice survives a restart. A typed limit is stored in metres.
        Fixture f{window, {window, preference}};
        f.key(SDLK_3);
        CHECK(f.text("DEPTH ") == "DEPTH 26.9 ft");
        openSettings(f);
        f.setting("Alarm limits");
        f.tap("Shallow depth");
        f.tap("1");
        f.tap("0");
        f.tap("Done");
        CHECK(f.app.state().panel == Panel::limits);
        f.tap("Save");
        CHECK(f.app.state().panel == Panel::settings);
        CHECK(std::abs(Limits::load(limits)->values[Limits::depth] - 3.048) < 1e-9);
        CHECK(has(f.scrollTo("Alarm limits:").readout(), "Shallow 10 ft"));
        // Opening and saving again changes nothing.
        f.setting("Alarm limits");
        f.tap("Save");
        CHECK(std::abs(Limits::load(limits)->values[Limits::depth] - 3.048) < 1e-9);
        setUnits({});
    }
}

// New data repaints a row. It never takes it away from the finger.
void background(SDL_Window* window) {
    Fixture f{window};
    f.key(SDLK_1);
    openSettings(f);
    const auto& row = f.scrollTo("Alarm limits:");
    const auto at = middle(row.bounds());
    const auto updates = [&] {
        f.app.receive(fix());
        f.app.receive({gpsd::Status::noFix});
        f.app.monitor();
        f.app.render();
    };
    f.finger(SDL_FINGERDOWN, at);
    updates();
    CHECK(f.starting("Alarm limits:") == &row);
    f.finger(SDL_FINGERUP, at);
    CHECK(f.app.state().panel == Panel::limits);
    f.tap("Cancel");

    f.tap("Go to Charts");
    const auto& first = f.scrollTo("Soundings:");
    const float y = first.bounds().y;
    f.finger(SDL_FINGERDOWN, {400, 400});
    f.finger(SDL_FINGERMOTION, {400, 360});
    updates();
    f.finger(SDL_FINGERMOTION, {400, 300});
    f.finger(SDL_FINGERUP, {400, 300});
    f.app.render();
    CHECK(f.starting("Display mode:")->bounds().y < y + 100 - 60);

    // MOB marks at once, also from the keypad.
    f.setting("Alarm limits");
    f.tap("CPA");
    f.app.receive(fix());
    f.tap("MOB");
    CHECK(f.app.state().panel == Panel::mob && f.app.state().mark);
    f.key(SDLK_ESCAPE);

    // An open list covers the page. One tap on MOB still marks.
    Fixture g{window};
    g.key(SDLK_1);
    openSettings(g);
    tapEnd(g, "Depths");
    g.app.receive(fix());
    g.tap("MOB");
    CHECK(g.app.state().panel == Panel::mob && g.app.state().mark);
}

#ifdef HELM_CHART_CELL
// The full chart: boat, downloads, the chart manager and the object details.
void display(SDL_Window* window) {
    Folder folder;
    // Nothing in this test may reach the internet.
    for (auto key : {"http_proxy", "https_proxy", "HTTPS_PROXY", "ALL_PROXY"})
        CHECK(SDL_setenv(key, "http://127.0.0.1:9", 1) == 0);
    Launch launch{.equipment = {.radar = false}};
    launch.storage.cacheDirectory = folder.path / "cache";
    launch.storage.navigationDatabase = folder.path / "routes.sqlite";
    auto& profile = launch.profile.emplace();
    profile.file = folder.path / "profile.json";
    profile.data["setup"]["completed"] = true;
    profile.data["vessel"] = {{"lengthMeters", 12}, {"beamMeters", 4}, {"draftMeters", 1.5}};
    profile.data["network"]["mode"] = "offline";
    profile.save(profile.file);
    const auto cell = folder.path / "US5TESTB" / "US5TESTB.000";
    writeChartCell(cell, -71.03, 42.35);
    CHECK(SDL_setenv("BBN_CHART_FILE", cell.string().c_str(), 1) == 0);
    Limits stored;
    stored.values[Limits::depth] = 4;
    CHECK(stored.save(folder.path / "mode.alarms.json"));

    Fixture f{window, {window, folder.path / "mode", launch}};
    f.app.startGps("off");
    f.key(SDLK_1);
    auto& engine = TestAccess::engine(f.app);
    engine.actions().centerOn({42.35, -71.03}).value();
    const auto until = [&](auto ready, std::chrono::seconds limit = 30s) {
        const auto end = gpsd::Clock::now() + limit;
        while (!ready()) {
            CHECK(gpsd::Clock::now() < end);
            SDL_Delay(10);
            f.app.render();
        }
    };
    until([&] { return has(f.text(strip), "US5TESTB 1:12"); }, 60s);

    // From the chart, chart updates are three taps away: strip, Settings, Check.
    f.tap(f.text(strip));
    f.tap("Settings");
    const auto* updates = f.starting("Chart updates:");
    CHECK(updates && updates->bounds().bottom() <= f.app.layout().body.bottom());
    CHECK(has(updates->readout(), "Downloads are off"));
    tapEnd(f, "Chart updates");
    CHECK(engine.options().snapshot().network.packsOnly && !engine.options().snapshot().network.offline);
    CHECK(read(profile.file)["network"]["mode"] == "packs-only");
    until([&] { return has(f.text("Chart updates:"), "Check failed"); }); // Without a network
    CHECK(has(f.text("Chart updates:"), "No internet, or no answer"));
    CHECK(f.app.state().panel == Panel::settings);
    tapEnd(f, "Chart downloads");
    CHECK(engine.options().snapshot().network.offline && read(profile.file)["network"]["mode"] == "offline");
    CHECK(has(f.text("Chart updates:"), "Downloads are off"));

    // With known updates, too, the button does what it says.
    using Updates = std::remove_reference_t<decltype(ObjectFixture::updates(f.app))>;
    const auto two = [] { return Updates{.state = Updates::State::known, .count = 2, .at = gpsd::Clock::now()}; };
    ObjectFixture::updates(f.app) = two();
    tapEnd(f, "Chart updates");
    CHECK(f.app.state().panel == Panel::settings && !engine.options().snapshot().network.offline);
    // The check goes on in the chart manager.
    f.setting("Manage charts");
    const auto back = [&] {
        for (int i = 0; i < 4 && f.app.state().panel == Panel::none; ++i) {
            f.app.render();
            f.key(SDLK_ESCAPE);
            f.app.render();
        }
        CHECK(f.app.state().panel == Panel::settings);
    };
    back();
    until([&] { return has(f.text("Chart updates:"), "Check failed"); });
    // What it found may be installed by now.
    ObjectFixture::updates(f.app) = two();
    f.app.render();
    CHECK(has(f.text("Chart updates:"), "2 updates"));
    f.setting("Manage charts");
    back();
    CHECK(has(f.text("Chart updates:"), "Not checked"));
    tapEnd(f, "Chart downloads");

    // The chart manager opens over the chart, works there and comes back.
    for (auto name : {"Manage charts", "Storage used", "Import from USB"}) {
        const auto y = f.scrollTo(std::string(name) + ":").bounds().y;
        f.setting(name);
        CHECK(f.app.state().page == Page::chart && f.app.state().panel == Panel::none);
        back();
        CHECK(f.starting(std::string(name) + ":")->bounds().y == y);
    }

    // Boat data goes to the chart and into the profile that the wizard uses.
    CHECK(has(f.scrollTo("Draft:").readout(), "1.5 m"));
    f.setting("Draft");
    for (auto key : {"2", ".", "2", "5", "Done"}) f.tap(key);
    CHECK(f.app.state().panel == Panel::settings && has(f.text("Draft:"), "2.25 m"));
    CHECK(f.app.vesselGeometry().draftMeters == 2.25);
    CHECK(read(profile.file)["vessel"]["draftMeters"] == 2.25);
    choose(f, "Boat dimensions", "feet");
    CHECK(has(f.scrollTo("Draft:").readout(), "7.38 ft") && read(profile.file)["vessel"]["draftMeters"] == 2.25);
    f.setting("Overhead clearance");
    f.tap("0");
    f.tap("Done");
    CHECK(read(profile.file)["routing"]["overheadClearanceMeters"] == 0);
    f.setting("Overhead clearance");
    f.tap("Clear");
    CHECK(!read(profile.file)["routing"].contains("overheadClearanceMeters"));

    // An edit that cannot be saved stays in use and goes with the next one.
    const auto away = folder.path / "away.json";
    fs::rename(profile.file, away);
    fs::create_directory(profile.file);
    f.setting("Draft");
    for (auto key : {"9", "Done"}) f.tap(key);
    CHECK(has(f.text("Draft:"), "9 ft"));
    fs::remove(profile.file);
    // Meanwhile another program changes the speed.
    auto other = read(away);
    other["units"]["speed"] = "mph";
    std::ofstream(profile.file) << other;
    f.setting("Beam");
    for (auto key : {"1", "0", "Done"}) f.tap(key);
    const auto near = [&](const char* key, double feet) {
        return std::abs(read(profile.file)["vessel"][key].get<double>() - feet * .3048) < 1e-6;
    };
    CHECK(near("draftMeters", 9) && near("beamMeters", 10));
    CHECK(std::abs(f.app.vesselGeometry().draftMeters.value() - 9 * .3048) < 1e-6);
    CHECK(read(profile.file)["units"]["speed"] == "mph" && helm::units().speed == Units::Speed::milesPerHour);
    other = read(profile.file);
    other["units"]["speed"] = "km/h";
    std::ofstream(profile.file) << other;
    choose(f, "Distance", "kilometres"); // Writes only the distance.
    CHECK(read(profile.file)["units"]["speed"] == "km/h" && helm::units().speed == Units::Speed::kilometresPerHour);

    // Depth units: chart, strip, gauge, limits and object details, all at once.
    choose(f, "Depths", "feet");
    CHECK(engine.options().snapshot().display.soundingUnits == api::Units::feet);
    CHECK(has(f.scrollTo("Alarm limits:").readout(), "Shallow 13.12 ft"));
    CHECK(read(folder.path / "mode.alarms.json")["shallowMetres"] == 4);
    CHECK(read(profile.file)["units"]["depth"] == "ft");
    choose(f, "Symbols and text", "Large");
    CHECK(engine.options().snapshot().display.symbolScale == 1.5);
    leaveSettings(f, SDLK_1);
    until([&] { return has(f.text(strip), "Depths in feet"); });
    f.drag({380, 180}, {438, 259}); // From the buoy to open water
    const auto& lines = ObjectFixture::lines(f.app);
    const auto said = [&](std::string_view unit) {
        return std::ranges::any_of(lines, [&](const auto& line) { return has(line, unit); });
    };
    until([&] { // The chart draws first.
        f.key(SDLK_F3); // The objects at the center of the chart
        CHECK(f.app.state().panel == Panel::objects);
        if (said(" 32.81 ft")) return true; // From 10 m
        f.key(SDLK_ESCAPE);
        return false;
    });
    CHECK(said(" 65.62 ft") && !said(" 10"));
    CHECK(read(folder.path / "mode.settings.json")["symbolScale"] == 1.5);
    setUnits({});
}
#endif
} // namespace

int main(int argc, char** argv) {
    return runTests(argc, argv, {everyRow, units, background},
#ifdef HELM_CHART_CELL
                    display
#else
                    nullptr
#endif
    );
}
