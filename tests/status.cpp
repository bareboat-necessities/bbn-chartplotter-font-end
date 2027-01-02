/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// The status strip and the Status page, used with a finger.
#include "fixture.hpp"
#include "app/launch.hpp"
#include <chart_api/chart/camera.hpp>
#include <array>
#include <fstream>
#ifdef HELM_CHART_CELL
#include <chart_api/chart/console.hpp>
void writeChartCell(const std::filesystem::path&, double longitude, double latitude);
#endif

namespace {
using namespace helm;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
namespace api = chart_api::chart;

constexpr std::pair<int, int> sizes[]{{800, 480}, {360, 640}};
constexpr std::string_view strip = "Status. ";

struct Folder {
    fs::path path = fs::temp_directory_path() /
                    ("helm-status-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Folder() { fs::create_directories(path); }
    ~Folder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

bool has(std::string_view text, std::string_view part) { return text.find(part) != text.npos; }

// Scroll the Status page with a finger until the whole row shows.
std::string row(Fixture& f, std::string_view name) {
    const auto area = f.app.layout().body;
    for (int i = 0; i < 12; ++i) {
        for (int n = 0; n < 200 && f.app.render(); ++n) SDL_Delay(10); // The list glides on after a swipe.
        if (const auto* widget = f.starting(name); widget && widget->bounds().bottom() < area.bottom()) return f.text(name);
        f.swipe({area.width / 2 - 60, area.bottom() - 40}, {area.width / 2 - 60, area.bottom() - 190});
    }
    throw std::runtime_error("No row " + std::string(name));
}
// Tap the button at the end of the row.
void fixRow(Fixture& f, std::string_view name) {
    row(f, name);
    const auto b = f.starting(name)->bounds();
    f.tap(uwd::Point{f.app.layout().body.width - 30, b.y + b.height / 2});
}

gpsd::Report fix(std::chrono::milliseconds age = 0ms) {
    gpsd::Report report{gpsd::Status::valid};
    report.expires = gpsd::Clock::now() + gpsd::lifetime - age;
    report.fix.position = api::GeoPosition{42.35, -71.03};
    report.fix.fix = api::FixQuality::standard;
    return report;
}

void everyPage(SDL_Window* window) {
    Fixture f{window};
    for (auto [w, h] : sizes) {
        f.resize(w, h);
        if (f.app.state().page != Page::home) f.tap("Home");
        for (auto key : {SDLK_UNKNOWN, SDLK_1, SDLK_2, SDLK_3}) {
            if (key) f.key(key);
            const auto* widget = f.starting(strip);
            CHECK(widget);
            const auto b = widget->bounds();
            CHECK(b.x == 0 && b.width == w && b.height >= 48 && b.bottom() == h);
            CHECK(f.app.layout().body.bottom() == b.y);
            for (auto part : {"NO CHART DISPLAY", "View 1:", "Depths in metres", "SIMULATED GPS"})
                CHECK(has(widget->readout(), part));
            CHECK(f.find("MOB"));
            const auto page = f.app.state().page;
            f.tap(widget->readout());
            CHECK(f.app.state().panel == Panel::status && f.find("MOB"));
            f.tap("Back");
            CHECK(f.app.state().panel == Panel::none && f.app.state().page == page);
        }
    }
    // The chart itself names its depth unit, and lets touches through.
    f.key(SDLK_1);
    CHECK(has(f.text("Depths in"), "Depths in metres"));
    const auto before = f.app.view();
    const auto b = f.starting("Depths in")->bounds();
    f.swipe({b.x + 20, b.bottom() - 10}, {b.x + 120, b.bottom() - 90});
    CHECK(f.app.view().center != before.center);
    f.resize(800, 480);
}

void page(SDL_Window* window) {
    Fixture f{window};
    for (auto [w, h] : sizes) {
        f.resize(w, h);
        f.key(SDLK_1);
        f.tap(f.text(strip));
        // Scroll down with a finger. Every row comes into view.
        std::string rows;
        for (auto name : {"GNSS: ", "Heading: ", "Depth sounder: ", "Wind: ", "AIS: ", "Radar: ", "Autopilot: ", "Charts: ",
                          "Forecast: ", "Recording: ", "Storage: ", "Alarm sound: "}) {
            CHECK(row(f, name).size() > std::string_view(name).size());
            rows += f.text(name) + "\n";
        }
        // Nothing that is not known reads as good.
        CHECK(has(rows, "AIS: No data") && has(rows, "Radar: Not connected"));
        CHECK(has(rows, h == 480 ? "Alarm sound: Not tested" : "Alarm sound: Tone played"));
        fixRow(f, "Alarm sound: ");
        for (int i = 0; i < 100 && !has(f.text("Alarm sound: "), "Tone played"); ++i) SDL_Delay(10);
        CHECK(has(f.text("Alarm sound: "), "Tone played"));
        f.tap("Back");
        CHECK(f.app.state().panel == Panel::none);
        f.tap(f.text(strip));

        // A device opens at its own sources and returns here.
        f.tap("Receivers");
        CHECK(f.app.state().panel == Panel::connections && f.find("MOB"));
        f.tap("Cancel");
        CHECK(f.app.state().panel == Panel::status);
        f.key(SDLK_ESCAPE);
        CHECK(f.app.state().panel == Panel::none && f.app.state().page == Page::chart);

        // The pilot panel comes back to the same place in the list.
        f.tap(f.text(strip));
        row(f, "Autopilot: ");
        const auto place = f.starting("Autopilot: ")->bounds();
        fixRow(f, "Autopilot: ");
        CHECK(f.app.state().panel == Panel::pilot);
        f.tap("Close");
        CHECK(f.app.state().panel == Panel::status && f.starting("Autopilot: ")->bounds().y == place.y);

        f.tap("MOB");
        CHECK(f.app.state().panel == Panel::mob && f.app.state().mark);
        f.key(SDLK_ESCAPE);
        CHECK(has(f.text(strip), "MOB ACTIVE"));
        f.app.receive(fix());
        f.key(SDLK_1);
    }
    f.resize(800, 480);
}

void receiver(SDL_Window* window) {
    Fixture f{window};
    f.key(SDLK_1);
    const auto says = [&](std::string_view words) { return has(f.text(strip), words); };
    f.app.receive(fix());
    CHECK(says("GPS fix, 42° 21.00' N"));
    using gpsd::Status;
    for (auto [state, words] : {std::pair{Status::searching, "SEARCHING FOR GPS"}, {Status::noFix, "NO GPS FIX"},
                                {Status::stale, "GPS STALE"}, {Status::ambiguous, "MULTIPLE GPS SOURCES"},
                                {Status::disconnected, "GPS DISCONNECTED"}, {Status::disabled, "GPS OFF"}}) {
        f.app.receive({state});
        CHECK(says(words) && !says("GPS fix"));
    }

    // A status change neither rebuilds the page nor ends a press or a drag.
    f.app.receive(fix());
    const auto* widget = f.starting(strip);
    const auto at = middle(widget->bounds());
    f.finger(SDL_FINGERDOWN, at);
    f.app.receive({Status::disconnected});
    CHECK(says("GPS DISCONNECTED") && f.starting(strip) == widget);
    f.finger(SDL_FINGERUP, at);
    CHECK(f.app.state().panel == Panel::status);
    CHECK(has(f.text("GNSS: "), "GPS DISCONNECTED"));
    f.app.receive(fix());
    CHECK(has(f.text("GNSS: "), "GPS fix"));
    f.tap("Back");

    f.finger(SDL_FINGERDOWN, {300, 300});
    f.finger(SDL_FINGERMOTION, {330, 300});
    const auto before = f.app.view();
    f.app.receive({Status::noFix});
    CHECK(says("NO GPS FIX"));
    f.finger(SDL_FINGERMOTION, {400, 300});
    CHECK(f.app.view().center != before.center);
    f.finger(SDL_FINGERUP, {400, 300});
}

// A receiver that falls silent is named before its last position expires.
void silence(SDL_Window* window) {
    Fixture f{window};
    f.app.startGps("off");
    f.key(SDLK_1);
    f.app.receive(fix());
    CHECK(has(f.text(strip), "GPS fix"));
    const auto began = gpsd::Clock::now();
    CHECK(f.app.timeout() >= 0 && f.app.timeout() <= 2000); // It wakes by itself to tell.
    while (!has(f.text(strip), "NO NEW FIX")) {
        CHECK(gpsd::Clock::now() - began < 3s);
        SDL_Delay(20);
    }
    CHECK(f.app.timeout() >= 0 && f.app.timeout() <= 1000);
    while (!has(f.text(strip), "GPS STALE")) {
        CHECK(gpsd::Clock::now() - began < 7s);
        SDL_Delay(20);
    }
    CHECK(has(f.text(strip), "GPS STALE 5 s"));
    while (!has(f.text(strip), "GPS STALE 6 s")) {
        CHECK(gpsd::Clock::now() - began < 8s);
        SDL_Delay(20);
    }
}

void recording(SDL_Window* window) {
    Folder folder;
    Fixture f{window, {window, folder.path / "mode"}};
    f.app.startGps("off");
    f.key(SDLK_1);
    f.tap(f.text(strip));
    CHECK(has(row(f, "Recording: "), "Off"));
    const auto voyages = [&] {
        std::vector<fs::path> files;
        if (fs::exists(folder.path / "voyages"))
            for (const auto& file : fs::directory_iterator(folder.path / "voyages")) files.push_back(file.path());
        return files;
    };
    const auto until = [&](auto ready) {
        const auto end = gpsd::Clock::now() + 5s;
        while (!ready()) {
            CHECK(gpsd::Clock::now() < end);
            SDL_Delay(10);
            f.app.render();
        }
    };
    fixRow(f, "Recording: ");
    fixRow(f, "Recording: "); // A second tap of wet fingers
    until([&] { return has(f.text("Recording: "), "Recording, voyage-"); });
    CHECK(voyages().size() == 1);
    CHECK(f.find("Stop"));
    SDL_Delay(750);
    fixRow(f, "Recording: ");
    until([&] { return has(f.text("Recording: "), "Off"); });
    CHECK(f.find("Start") && !f.find("Stop"));
}

#ifdef HELM_CHART_CELL
// A rendered chart: overzoom, depth units, missing and broken charts.
void display(SDL_Window* window) {
    Folder folder;
    api::StorageOptions storage;
    storage.cacheDirectory = folder.path / "cache";
    storage.navigationDatabase = folder.path / "routes.sqlite";
    const auto launch = [&] { return Launch{.storage = storage, .equipment = {.radar = false}}; };
    const auto until = [&](Fixture& f, std::string_view words, std::chrono::seconds limit) {
        const auto end = gpsd::Clock::now() + limit;
        while (!has(f.text(strip), words)) {
            if (gpsd::Clock::now() > end)
                throw std::runtime_error("No " + std::string(words) + " in " + f.text(strip));
            SDL_Delay(10);
        }
    };
    const auto cell = folder.path / "US5TESTB" / "US5TESTB.000";
    writeChartCell(cell, -71.03, 42.35);
    CHECK(SDL_setenv("BBN_CHART_FILE", cell.string().c_str(), 1) == 0);
    {
        Fixture f{window, {window, folder.path / "mode", launch()}};
        f.key(SDLK_1);
        TestAccess::engine(f.app).actions().centerOn({42.35, -71.03}).value();
        until(f, "US5TESTB 1:12", 60s);
        until(f, "Depths in metres", 5s);
        const auto& chart = f.app.chartStatus();
        CHECK(chart.coverage == charts::Coverage::detailed && chart.native == 12000);

        // Zoom in and out with the button. The words must follow the factor.
        const auto check = [&] {
            f.app.render();
            const auto said = f.text(strip);
            const double factor = chart.native / ::chart::displayedScale(f.app.view());
            if (factor >= 10) CHECK(has(said, "EXTREME OVERZOOM") && has(f.text("EXTREME OVERZOOM"), "×"));
            else if (factor >= 4) CHECK(has(said, "OVERZOOM") && !has(said, "EXTREME") && !f.text("OVERZOOM").empty());
            else if (factor >= 2) CHECK(has(said, "Enlarged") && !has(said, "OVERZOOM"));
            else if (factor < 1.9) CHECK(!has(said, "Enlarged") && !has(said, "OVERZOOM") && f.text("OVERZOOM").empty());
            return factor;
        };
        bool warned{}, extreme{};
        double factor{};
        for (int i = 0; i < 12 && factor < 16; ++i) {
            factor = check();
            warned |= factor >= 4 && factor < 10;
            extreme |= factor >= 10;
            f.tap("Zoom in");
        }
        CHECK(warned && extreme);
        for (int i = 0; i < 12 && check() > 1; ++i) f.tap("Zoom out");
        CHECK(check() <= 1);

        // A console at the lower edge moves the notice up. The chart manager hides it.
        const auto body = f.app.layout().body;
        const auto above = [&] { return f.starting("Depths in")->bounds().bottom() < body.y + body.height / 2; };
        CHECK(!above());
        f.tap("Routes");
        CHECK(above());
        f.key(SDLK_ESCAPE);
        CHECK(!above());

        // The chart manager keeps the chart. The forecast row says so, rather than do nothing.
        const auto manager = [&] {
            SDL_Event event{};
            event.type = SDL_KEYDOWN;
            event.key.keysym.sym = SDLK_k;
            event.key.keysym.mod = KMOD_LCTRL;
            CHECK(f.app.handle(event));
        };
        manager();
        f.tap(f.text(strip));
        CHECK(has(row(f, "Forecast: "), "Close the chart manager first"));
        fixRow(f, "Forecast: ");
        CHECK(f.app.state().panel == Panel::status);
        f.key(SDLK_ESCAPE);
        manager();
        f.tap(f.text(strip));
        CHECK(!has(row(f, "Forecast: "), "Close the chart manager first"));
        f.key(SDLK_ESCAPE);

        // No button covers it, also with an anchor watch and in portrait.
        auto& actions = TestAccess::engine(f.app).actions();
        const auto camera = actions.view();
        const auto shape = [&](int w, int h) {
            SDL_SetWindowSize(window, w, h);
            SDL_Event event{};
            event.type = SDL_WINDOWEVENT;
            event.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
            CHECK(f.app.handle(event));
            f.app.render();
        };
        f.app.startGps("off");
        const auto here = [&] {
            auto report = fix();
            report.receiver = {11, "fixture"};
            report.fix.horizontalAccuracyMeters = 2.5;
            f.app.receive(report);
        };
        here();
        f.key(SDLK_F9);
        f.tap("Arm at GNSS");
        for (auto [w, h] : {std::pair{360, 640}, {800, 480}}) {
            shape(w, h);
            CHECK(f.find("Inspect anchor"));
            CHECK(f.covered().empty());
            CHECK(f.notice()->bounds().y > 200);
            f.key(SDLK_F9);
            f.tap("Disarm…");
            f.tap("Disarm now");
            f.key(SDLK_F9);
            f.tap("Pick on chart");
            CHECK(f.find("Use crosshair") && f.covered().empty());
            f.tap("Use crosshair");
            here();
            f.tap("Arm at chart point");
        }
        f.key(SDLK_F9);
        f.tap("Disarm…");
        f.tap("Disarm now");
        actions.restore(camera, actions.viewport());

        // The unit changes on the chart and in the strip, without a restart.
        until(f, "Depths in metres", 30s);
        auto& options = TestAccess::engine(f.app).options();
        for (auto [unit, words] : {std::pair{api::Units::feet, "Depths in feet"},
                                   {api::Units::fathoms, "Depths in fathoms"},
                                   {api::Units::metres, "Depths in metres"}}) {
            auto display = options.snapshot().display;
            display.soundingUnits = unit;
            CHECK(options.set(&api::EngineOptions::display, display));
            until(f, words, 5s);
            CHECK(!f.text(words).empty());
        }
    }
    std::ofstream(cell) << "This is not a chart";
    {
        Fixture f{window, {window, folder.path / "mode", launch()}};
        f.key(SDLK_1);
        until(f, "CHART FAILED", 5s);
        CHECK(!f.text("CHART FAILED").empty());
        f.tap(f.text(strip));
        CHECK(has(row(f, "Charts: "), "CHART FAILED"));
    }
    CHECK(SDL_setenv("BBN_CHART_FILE", "", 1) == 0);
    {
        Fixture f{window, {window, folder.path / "mode", launch()}};
        f.app.startGps("off");
        f.key(SDLK_1);
        until(f, "NO CHARTS INSTALLED", 5s);
        // Two taps lead from the chart to the chart manager, and closing it leads back.
        f.tap(f.text(strip));
        fixRow(f, "Charts: ");
        CHECK(f.app.state().panel == Panel::none && f.app.state().page == Page::chart);
        f.app.render();
        f.key(SDLK_ESCAPE);
        f.app.render();
        CHECK(f.app.state().panel == Panel::status);
    }
}
#endif
} // namespace

int main(int argc, char** argv) try {
    CHECK(SDL_setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
    unsigned flags = SDL_WINDOW_RESIZABLE;
    const bool rendered = argc == 2 && std::string_view(argv[1]) == "--display";
#ifdef HELM_CHART_CELL
    if (rendered) {
        chart_api::chart::initializeRuntime();
        flags |= SDL_WINDOW_VULKAN;
    }
#endif
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);
    struct Cleanup {
        ~Cleanup() { SDL_Quit(); }
    } cleanup;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Status", 0, 0, 800, 480, flags), SDL_DestroyWindow);
    CHECK(window);
#ifdef HELM_CHART_CELL
    if (rendered) {
        display(window.get());
        return 0;
    }
#endif
    everyPage(window.get());
    page(window.get());
    receiver(window.get());
    silence(window.get());
    recording(window.get());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
