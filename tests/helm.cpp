#include "app/helm.hpp"
#include "app/launch.hpp"
#ifdef HELM_GUIDANCE_FIXTURES
#include "ui/route/guidance.hpp"
#include <chart_api/testing/harbour.hpp>
namespace helm {
struct GuidanceFixture {
    static chart::Engine& engine(Helm& app) { return *app.engine; }
};
}
#endif
#include "ui/connections/instruments.hpp"
#ifndef CHART_API_CHART_CAMERA_ONLY
#include "ui/marks.hpp"
#ifdef HELM_OBJECT_FIXTURE
#include "chart/tools.hpp"
#include <chart_api/chart/coordinates.hpp>
void writeObjectFixture(const std::filesystem::path&);
namespace helm {
struct ObjectFixture {
    static auto& objects(Helm& app) { return app.tools->objects; }
};
}
#endif
#include "vessel_data/events/mailbox.hpp"
#include "vessel_data/replay/journal.hpp"
#include <chart_api/chart/console.hpp>
namespace helm {
struct SetupFixture {
    static alarms::Service& service(Helm& app) { return app.alarmService; }
    static void shallow(Helm& app, double reading) {
        app.shallowMetres = 2.;
        app.depthAlarm.sample(app.alarmService, 2., reading, 0);
        if (reading > 2.3) app.shallowMetres = 0;
    }
};
}

#endif
#include <chart_api/chart/camera.hpp>
#include <array>
#include <chrono>
#include <uwd/wind_instrument.hpp>
#include <uwd/numeric_display.hpp>
#include <uwd/controls/network_input.hpp>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace {
using namespace helm;

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition))                                                                                    \
            throw std::runtime_error("line " + std::to_string(__LINE__) + " failed: " #condition);           \
    } while (false)

struct Fixture {
    SDL_Window* window;
    Helm app{window, "test-mode"};

    void key(SDL_Keycode code, bool repeat = false) {
        SDL_Event event{};
        event.type = SDL_KEYDOWN;
        event.key.keysym.sym = code;
        event.key.repeat = repeat;
        CHECK(app.handle(event));
    }

    void mouse(Uint32 type, int x, int y, Uint32 ageMs = 0, Uint8 button = SDL_BUTTON_LEFT) {
        SDL_Event event{};
        event.type = type;
        event.common.timestamp = SDL_GetTicks() - ageMs;
        if (type == SDL_MOUSEMOTION) {
            event.motion.state = SDL_BUTTON(button);
            event.motion.x = x;
            event.motion.y = y;
        } else {
            event.button.button = button;
            event.button.x = x;
            event.button.y = y;
        }
        CHECK(app.handle(event));
    }

    void click(int x, int y) {
        mouse(SDL_MOUSEBUTTONDOWN, x, y);
        mouse(SDL_MOUSEBUTTONUP, x, y);
    }

    void touch(Uint32 type, float x, float y, SDL_FingerID id = 1, Uint32 ageMs = 0) {
        SDL_Event event{};
        event.type = type;
        event.tfinger.timestamp = SDL_GetTicks() - ageMs;
        event.tfinger.windowID = SDL_GetWindowID(window);
        event.tfinger.fingerId = id;
        event.tfinger.touchId = 2;
        event.tfinger.x = x;
        event.tfinger.y = y;
        CHECK(app.handle(event));
    }

    const uwd::Widget* find(std::string_view label, const uwd::Container* root = nullptr) {
        if (!root) {
            app.render();
            root = &app.controls();
        }
        for (const auto& child : root->children()) {
            if (child->readout() == label) return child.get();
            if (auto group = dynamic_cast<const uwd::Container*>(child.get()))
                if (auto match = find(label, group)) return match;
        }
        return nullptr;
    }
    void tap(std::string_view label) {
        auto button = find(label);
        if (!button) throw std::runtime_error("Missing " + std::string(label));
        auto b = button->bounds();
        CHECK(b.height >= 48 && b.width >= 48);
        int w,h;
        SDL_GetWindowSize(window, &w, &h);
        const float x = (b.x + b.width/2)/w, y = (b.y + b.height/2)/h;
        CHECK(x>0 && x<1 && y>0 && y<1);
        touch(SDL_FINGERDOWN, x,y);
        touch(SDL_FINGERUP, x,y);
    }

    void resize(int width, int height) {
        SDL_SetWindowSize(window, width, height);
        SDL_Event event{};
        event.type = SDL_WINDOWEVENT;
        event.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
        CHECK(app.handle(event));
        auto minute = [] { return std::chrono::floor<std::chrono::minutes>(std::chrono::system_clock::now()); };
        const auto before = minute();
        CHECK(app.render());
        const auto* surface = SDL_GetWindowSurface(window);
        CHECK(surface && surface->w == width && surface->h == height);
        CHECK(app.layout().body.width == width);
        // A slow first frame can straddle the header's UTC minute refresh.
        // Still require an idle renderer immediately after that refresh.
        if (app.render()) {
            CHECK(before != minute());
            CHECK(!app.render());
        }
    }
};

#ifndef CHART_API_CHART_CAMERA_ONLY
void eventually(Fixture& f, auto check) {
    auto end = gpsd::Clock::now() + std::chrono::seconds(6);
    while (!check()) {
        CHECK(gpsd::Clock::now() < end);
        SDL_Delay(15);
        f.app.render();
    }
}

#ifdef HELM_GUIDANCE_FIXTURES
// Use the same offline chart and routing service as the route console tests.
void guidance(SDL_Window* window, const std::filesystem::path& cache) {
    namespace api = chart_api::chart;
    using ::chart::app::routeStatus;
    using namespace std::chrono;
    std::filesystem::create_directories(cache);
    api::StorageOptions storage;
    storage.cacheDirectory = cache;
    storage.navigationDatabase = cache / "routes.sqlite";
    storage.featureDatabase = cache / "features.sqlite";
    chart_api::testing::harbour(storage.featureDatabase, chart_api::testing::Edition::one);
    Fixture f{window, {window, cache / "mode", storage}};
    f.key(SDLK_1);
    auto& engine = GuidanceFixture::engine(f.app);
    auto& routing = engine.routing();
    auto live = [&] { return engine.navigation().snapshot().route; };
    api::RoutingProfile boat{.lengthMeters = 10, .beamMeters = 3, .draftMeters = 2, .airDraftMeters = 14};
    boat.name = "Boat";
    boat.crossTrackLimitMeters = 20;
    boat.cruisingSpeedKnots = 5;
    routing.setActiveProfile(boat).value();
    const auto result = routing.validate({{0, 0}, {0, .01}, {.01, .01}}, boat).waitForResult().value();
    CHECK(result->hasValidatedRoute());
    const auto& route = result->preferred();
    CHECK(route.legs.size() == 2);
    api::RouteDraft labels;
    for (const auto p : route.waypoints) labels.points.push_back({p});
    labels.points[1].name = "Channel East";
    labels.points[2].name = "North Pier";
    auto fix = [&](api::GeoPosition p, bool paint = true) {
        gpsd::Report report{gpsd::Status::valid};
        report.expires = gpsd::Clock::now() + gpsd::lifetime;
        report.fix.position = p;
        report.fix.fix = api::FixQuality::standard;
        report.fix.horizontalAccuracyMeters = 0;
        report.fix.courseOverGroundTrue = 90;
        report.fix.speedOverGroundKnots = 5;
        f.app.receive(report);
        if (paint) f.app.render();
    };
    fix({0, 0});
    routing.startGuidance(route.id, 0, labels).value();
    fix({-.00008, .001});
    CHECK(live()->target == "Channel East" && live()->destination == "North Pier");
    CHECK(live()->side == api::TrackSide::starboard && live()->waypointEta && live()->destinationEta);
    CHECK(::chart::app::routeClock(sys_days{2026y/May/2}, sys_days{2026y/May/3} + 2h + 5min) == "02:05 +1d");
    f.tap("Guidance");
    CHECK(f.app.state().panel == Panel::guidance);
    auto parity = [&] {
        f.app.render();
        const auto s = *live();
        std::vector<std::optional<double>> values;
        for (const auto& child : f.app.controls().children())
            if (auto gauge = dynamic_cast<const uwd::NumericDisplay*>(child.get()))
                values.push_back(gauge->reading().value);
        CHECK(values.size() == 3);
        CHECK(values[0] == s.bearingTrue && values[2] == s.velocityMadeGoodKnots);
        CHECK(values[1] == (s.distanceMeters ? std::optional{*s.distanceMeters / 1852.} : std::nullopt));
    };
    parity();
    f.tap("Next");
    f.tap("Cancel");
    CHECK(live()->leg == 0);
    f.tap("Next");
    f.tap("Confirm next"); // Engine still requires arrival.
    CHECK(live()->leg == 0);
    f.tap("Pause");
    CHECK(live()->suspended);
    f.tap("Close");
    f.key(SDLK_2);
    f.tap("Guidance");
    f.tap("Resume");
    CHECK(!live()->suspended);
    f.tap("Close");
    f.key(SDLK_3);
    f.key(SDLK_F10);
    CHECK(f.app.state().panel == Panel::guidance && live()->leg == 0);
    f.key(SDLK_m);
    f.app.render();
    CHECK(f.app.state().mobActive && !f.find("Guidance"));
    f.key(SDLK_ESCAPE);
    f.app.render();
    f.key(SDLK_RETURN);
    f.app.render();
    CHECK(!f.app.state().mobActive && live()->leg == 0);
    f.tap("Guidance");
    gpsd::Report stale{gpsd::Status::valid};
    stale.expires = gpsd::Clock::now() - 1s;
    stale.fix = engine.navigation().snapshot().state;
    f.app.receive(stale);
    parity();
    CHECK(routeStatus(*live()) == "Fix lost" && !live()->waypointEta && !live()->destinationEta);
    fix({-.0002, .002});
    CHECK(routeStatus(*live()) == "Recheck passage");
    fix({-.0004, .002});
    CHECK(routeStatus(*live()) == "Off track");
    fix({-.00008, .002});
    parity();
    CHECK(live()->waypointEta);
    f.tap("Close");

    auto resize = [&](int w, int h) {
        SDL_SetWindowSize(window, w, h);
        SDL_Event event{};
        event.type = SDL_WINDOWEVENT;
        event.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
        CHECK(f.app.handle(event));
        f.app.render();
        CHECK(f.app.layout().body.width == w);
    };
    for (const std::string mode : {"Day", "Dusk", "Night"}) {
        f.key(SDLK_d);
        f.tap(mode);
        std::string name = mode;
        name[0] = char(std::tolower(name[0]));
        const auto base = "guidance-" + name;
        fix({-.00008, .002});
        f.tap("Guidance");
        f.app.render();
        f.app.snapshot(cache / (base + "-800x480.png"));
        resize(360, 640);
        fix({-.00008, .002});
        f.app.snapshot(cache / (base + "-360x640.png"));
        f.tap("Close");
        resize(800, 480);
    }
    fix({0, .002});
    fix(route.legs[0].end);
    CHECK(routeStatus(*live()) == "Arrived");
    f.tap("Guidance");
    f.tap("Next");
    f.tap("Confirm next");
    CHECK(live()->leg == 1 && live()->target == "North Pier");
    f.tap("Stop");
    f.tap("Cancel");
    CHECK(live()->leg == 1);
    f.tap("Stop");
    // A confirmation cannot survive a new activation, even of the same route.
    routing.stopGuidance();
    fix({0, 0}, false);
    routing.startGuidance(route.id, 0, labels).value();
    f.app.render();
    CHECK(!f.find("Confirm stop") && f.app.state().panel == Panel::guidance);
    fix({-.0005, .0102});
    CHECK(routeStatus(*live()) == "Missed");
    f.tap("Stop");
    f.tap("Confirm stop");
    CHECK(!live() && !f.find("Guidance") && f.find("Routes"));
}
#endif

// The loopback server waits for the wizard to render before raising a
// third alarm. Only its sound callback can send F8 to exit the wizard.
void setupScanners(SDL_Window* window, const std::string& root) {
    namespace fs = std::filesystem;
    using namespace alarms;
    const auto dir = fs::current_path();
    std::ofstream(dir / "mode.radar") << root << "\nA\n0.65 1 1 B\n";
    Launch launch;
    launch.storage.cacheDirectory = dir;
    launch.storage.navigationDatabase = dir / "routes.sqlite";
    launch.profile = chart_api::chart::setup::Profile::read(dir / "profile.json");
    Fixture f{window, {window, dir / "mode", launch}};
    auto& service = SetupFixture::service(f.app);
    const Key first{Condition::radar, root + "/A/guard"}, second{Condition::radar, root + "/B/guard"};
    const Key late{Condition::radar, root + "/A/late"};
    auto entry = [&](const Key& key) -> std::optional<Entry> {
        for (const auto& e : service.list()) if (e.event.key == key) return e;
        return {};
    };
    bool sounded = false;
    service = Service([&](bool on) {
        if (on && !sounded && entry(late)) {
            sounded = true;
            SDL_Event event{};
            event.type = SDL_KEYDOWN;
            event.key.keysym.sym = SDLK_F8;
            CHECK(SDL_PushEvent(&event) == 1);
        }
        return true;
    });
    f.app.startGps("off");
    eventually(f, [&] { f.app.monitor(); return entry(first) && entry(second); });
    CHECK(!f.app.anchorWatch().guard());
    const auto a = entry(first), b = entry(second);
    f.key(SDLK_F6);
    f.tap("Cancel");
    CHECK(!f.app.settingsRequested());
    service.acknowledge(first);
    service.silence();
    f.tap("Settings");
    f.tap("Setup wizard");
    f.tap("Enter setup");
    CHECK(!entry(late) && f.app.settingsRequested());
    CHECK(!f.app.runSetup(launch));
    CHECK(sounded && f.app.state().panel == Panel::alarms && entry(late) && entry(late)->audible());
    CHECK(entry(first) && entry(first)->started == a->started && entry(first)->acknowledged);
    CHECK(entry(second) && entry(second)->started == b->started && entry(second)->silenced);
}

// Live-session wiring with generated receiver reports, no external equipment.
void anchorWatch(SDL_Window* window, const std::filesystem::path& cache, bool captures) {
    std::filesystem::create_directories(cache);
    chart_api::chart::StorageOptions storage;
    storage.cacheDirectory = cache;
    storage.navigationDatabase = cache / "routes.sqlite";
    const auto pref = cache / "mode";
    auto fix = [&](Fixture& f, double longitude, anchor::Clock::time_point now = anchor::Clock::now()) {
        gpsd::Report report{gpsd::Status::valid};
        report.expires = gpsd::Clock::now() + gpsd::lifetime;
        report.receiver = {11, "fixture"};
        report.fix.position = chart_api::chart::GeoPosition{42, longitude};
        report.fix.fix = chart_api::chart::FixQuality::standard;
        report.fix.horizontalAccuracyMeters = 2.5;
        f.app.receive(report);
        f.app.monitor(now);
    };
    {
        Launch launch{.storage = storage, .profile = chart_api::chart::setup::Profile::read(cache / "profile.json")};
        Fixture f{window, {window, pref, launch}};
        f.app.startGps("off");
        f.app.monitor();
        const auto& watch = f.app.anchorWatch();
        // With the watch off, GNSS unavailable still requires confirmation.
        CHECK(!watch.guard() && f.app.topAlarm());
        f.key(SDLK_F6);
        f.tap("Cancel");
        CHECK(!f.app.settingsRequested());
        f.tap("Settings");
        f.tap("Setup wizard");
        f.tap("Enter setup");
        auto leaveWizard = [&](SDL_Keycode key, bool saved = false) {
            CHECK(f.app.settingsRequested());
            SDL_Event event{};
            event.type = key == SDLK_UNKNOWN ? SDL_QUIT : SDL_KEYDOWN;
            event.key.keysym.sym = key;
            CHECK(SDL_PushEvent(&event) == 1);
            CHECK(f.app.runSetup(launch) == saved);
            CHECK(!f.app.settingsRequested() && SDL_GetWindowID(window));
            f.app.render();
        };
        const auto gnss = f.app.topAlarm()->started;
        leaveWizard(SDLK_F8);
        CHECK(f.app.state().panel == Panel::alarms && f.app.topAlarm()->started == gnss);
        f.tap("Close");

        CHECK(!SDL_HasEvent(SDL_QUIT));
        f.key(SDLK_F6);
        f.tap("Enter setup");
        leaveWizard(SDLK_UNKNOWN);
        SDL_Event quit{};
        CHECK(SDL_PeepEvents(&quit, 1, SDL_GETEVENT, SDL_QUIT, SDL_QUIT) == 1);
        CHECK(!f.app.handle(quit) && !SDL_HasEvent(SDL_QUIT));

        // Inject at the alarm service boundary, so this Vulkan test also
        // exercises Windows without requiring a physical scanner or sound card.
        using namespace alarms;
        auto& service = SetupFixture::service(f.app);
        const Key a{Condition::radar, "mock/A/guard"}, b{Condition::radar, "mock/B/guard"};
        const Key ship{Condition::encounter, "AIS 234567890"};
        service.report({a, Severity::danger, "A · Guard"});
        service.report({b, Severity::danger, "B · Guard"});
        service.acknowledge(a);
        service.silence();
        service.report({ship, Severity::warning, "Approach AIS 234567890"});
        SetupFixture::shallow(f.app, 1.);
        const auto before = service.list();
        f.key(SDLK_F6);
        CHECK(f.find("Cancel"));
        for (auto [width,height] : {std::pair{800,480}, std::pair{360,640}, std::pair{800,480}}) {
            SDL_SetWindowSize(window, width, height);
            SDL_Event resize{};
            resize.type = SDL_WINDOWEVENT;
            resize.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
            CHECK(f.app.handle(resize));
            f.app.render();
            f.app.snapshot(cache / ("setup-" + std::to_string(width) + ".png"));
        }
        f.tap("Enter setup");
        auto& profile = *launch.profile;
        profile.data["setup"]["completed"] = true;
        profile.save(profile.file);
        leaveWizard(SDLK_RETURN, true);
        CHECK(service.size() == before.size());
        for (const auto& previous : before) {
            auto current = service.list();
            auto found = std::ranges::find_if(current, [&](const auto& e) { return e.event.key == previous.event.key; });
            CHECK(found != current.end() && found->started == previous.started &&
                  found->event.severity == previous.event.severity && found->acknowledged == previous.acknowledged &&
                  found->silenced == previous.silenced);
        }
        CHECK(service.history().back().event.status == Status::unavailable); // Depth stream lost during setup.
        SetupFixture::shallow(f.app, 3.);
        service.resolve(a);
        service.resolve(b);
        service.resolve(ship);
        CHECK(service.size() == 1);
        f.tap("Anchor Watch");
        f.tap("Arm at GNSS");
        CHECK(!watch.guard());
        gpsd::Report stale{gpsd::Status::valid};
        stale.fix.position = chart_api::chart::GeoPosition{42, -71.};
        stale.receiver = {11, "fixture"};
        stale.fix.fix = chart_api::chart::FixQuality::standard;
        stale.expires = gpsd::Clock::now();
        f.app.receive(stale);
        f.tap("Arm at GNSS");
        CHECK(!watch.guard());
        fix(f, -71.);
        f.tap("Arm at GNSS");
        CHECK(watch.guard() && f.app.state().page == Page::chart);
        fix(f, -70.99975);
        CHECK(watch.status() == anchor::Status::inside && watch.distance && *watch.distance > 18);
        auto center = watch.guard()->center;
        f.tap("Inspect anchor");
        f.tap("+5 m");
        CHECK(watch.guard()->radius == 50);
        f.tap("Save radius");
        CHECK(watch.guard()->radius == 55 && watch.guard()->center == center);
        f.tap("Show circle");
        if (captures) {
            for (auto [w, h] : {std::pair{800, 480}, std::pair{360, 640}}) {
                SDL_SetWindowSize(window, w, h);
                SDL_Event event{};
                event.type = SDL_WINDOWEVENT;
                event.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
                CHECK(f.app.handle(event));
                for (auto mode : modeNames) {
                    f.key(SDLK_d);
                    f.tap(mode);
                    fix(f, -70.99975);
                    f.app.render();
                    auto save = [&](std::string name) {
                        f.app.snapshot(cache / (name + "-" + std::to_string(w) + "-" + mode + ".png"));
                    };
                    save("guard");
                    f.key(SDLK_F9);
                    f.app.render();
                    save("watch");
                    f.tap("Close");
                }
            }
        }
        f.key(SDLK_2);
        f.app.receive({gpsd::Status::noFix});
        f.app.monitor();
        CHECK(watch.status() == anchor::Status::noFix && watch.guard()->center == center);
        f.key(SDLK_3);
        fix(f, -70.999);
        CHECK(watch.status() == anchor::Status::pending);
        f.key(SDLK_HOME);
        f.key(SDLK_F6);
        CHECK(!f.app.settingsRequested() && f.find("Cancel"));
        f.key(SDLK_F6);
        CHECK(!f.app.settingsRequested());
        fix(f, -70.999);
        CHECK(watch.status() == anchor::Status::pending && !watch.gap());
        f.tap("Cancel");
        CHECK(!f.app.settingsRequested() && watch.status() == anchor::Status::pending);
        f.tap("Settings");
        f.tap("Setup wizard");
        CHECK(!f.app.settingsRequested());
        f.app.receive({gpsd::Status::noFix});
        f.app.monitor();
        CHECK(watch.status() == anchor::Status::noFix && f.app.topAlarm() && f.app.topAlarm()->audible());
        // A lost fix resets the breach timer. Supply fresh GNSS observations
        // on a controlled clock while the setup warning remains open.
        const auto start = anchor::Clock::now();
        for (int ms : {0, 1000, 2000, 3000, 4000, 4999}) {
            fix(f, -70.999, start + std::chrono::milliseconds(ms));
            CHECK(watch.status() == anchor::Status::pending && !watch.breached());
        }
        fix(f, -70.999, start + std::chrono::seconds(5));
        CHECK(watch.breached() && f.find("Cancel"));
        CHECK(f.app.topAlarm() && f.app.topAlarm()->event.key.condition == alarms::Condition::anchor &&
              f.app.topAlarm()->audible());
        f.key(SDLK_ESCAPE);
        CHECK(!f.app.settingsRequested() && !watch.gap() && watch.breached() && f.app.topAlarm()->audible());
        if (captures) {
            f.tap("Alarms");
            f.tap("Acknowledge");
            CHECK(f.app.topAlarm() && f.app.topAlarm()->acknowledged);
            CHECK(watch.breached() && watch.guard()->center == center);
            f.tap("Close");
        }
        f.tap("Settings");
        f.tap("Setup wizard");
        f.tap("Enter setup");
        CHECK(f.app.settingsRequested() && f.app.prepareToClose());
        const auto alarm = f.app.topAlarm()->started;
        leaveWizard(SDLK_ESCAPE);
        CHECK(watch.breached() && f.app.topAlarm()->started == alarm);
        CHECK(watch.guard()->center == center && watch.guard()->radius == 55 && !watch.gap());
    }
    {
        Fixture demo{window, {window, pref, Launch{.storage = storage, .demo = true}}};
        CHECK(!demo.app.anchorWatch().guard());
    }
    Fixture f{window, {window, pref, storage}};
    f.app.startGps("off");
    const auto& watch = f.app.anchorWatch();
    CHECK(watch.guard() && watch.gap() && watch.guard()->radius == 55);
    f.app.monitor();
    CHECK(watch.status() == anchor::Status::noFix);
    CHECK(watch.guard()->reference == "11/fixture" && watch.guard()->center.longitude == -71.);
    bool warned = false;
    for (const auto& entry : f.app.events().list())
        if (entry.event.key == alarms::Key{alarms::Condition::anchor, "restart"}) warned = entry.audible();
    CHECK(warned);
    f.key(SDLK_F9);
    f.tap("Review gap");
    fix(f, -71.);
    f.key(SDLK_F9);
    f.tap("Disarm…");
    f.tap("Keep armed");
    CHECK(watch.guard());
    f.tap("Disarm…");
    f.tap("Disarm now");
    CHECK(!watch.guard());
    f.key(SDLK_F9);
    f.tap("Pick on chart");
    f.key(SDLK_RIGHT);
    f.tap("Use crosshair");
    f.app.receive({gpsd::Status::noFix});
    f.tap("Arm at chart point");
    CHECK(!watch.guard());
    fix(f, -71.);
    f.tap("Arm at chart point");
    CHECK(watch.guard() && std::abs(watch.guard()->center.longitude + 71.) > 1e-7);
    f.key(SDLK_F9);
    f.tap("Disarm…");
    f.tap("Disarm now");
    CHECK(!watch.guard());
}

void storageFailures(SDL_Window* window, const std::filesystem::path& cache) {
    namespace fs = std::filesystem;
    const auto path = cache / "man-overboard";
    const auto backup = cache / "backup";
    auto block = [&] {
        fs::create_directories(path);
        std::ofstream(path / "block") << "cannot replace or remove this directory";
    };
    auto unblock = [&] {
        fs::remove(path / "block");
        fs::remove(path);
    };
    chart_api::chart::StorageOptions storage;
    storage.cacheDirectory = cache;
    storage.navigationDatabase = cache / "routes.sqlite";
    fs::create_directories(cache);
    {
        Fixture f{window, {window, cache / "mode", storage}};
        f.app.startGps("off");
        block();
        f.key(SDLK_m);
        f.app.render();
        auto warning = [&] { return f.app.state().mobWarning; };
        eventually(f, [&] { return warning() == MobWarning::unsaved; });
        CHECK(f.app.state().mobActive);
        f.app.snapshot(cache / "unsaved.png");
        f.key(SDLK_PAUSE);
        f.app.render();
        CHECK(warning() == MobWarning::unsaved);
        unblock();
        eventually(f, [&] { return warning() == MobWarning::none; });
        auto first = ::chart::readManOverboard(cache);
        CHECK(first && !first->position);
        fs::rename(path, backup);
        block();
        f.click(310, 130);
        f.app.render();
        eventually(f, [&] { return warning() == MobWarning::unsaved; });
        unblock();
        fs::rename(backup, path);
        eventually(f, [&] { return warning() == MobWarning::none; });
        eventually(f, [&] { auto m = ::chart::readManOverboard(cache); return m && m->position; });
        auto placed = ::chart::readManOverboard(cache);
        CHECK(placed && placed->position && placed->pressed == first->pressed);
        fs::rename(path, backup);
        block();
        f.key(SDLK_ESCAPE);
        f.app.render();
        f.key(SDLK_RETURN);
        f.app.render();
        eventually(f, [&] { return warning() == MobWarning::removalFailed; });
        CHECK(!f.app.state().mobActive);
        f.app.snapshot(cache / "removal.png");
        unblock();
        fs::rename(backup, path);
        eventually(f, [&] { return warning() == MobWarning::none; });
        CHECK(!fs::exists(path));
    }
    Fixture restarted{window, {window, cache / "mode", storage}};
    restarted.app.startGps("off");
    restarted.app.render();
    CHECK(!restarted.app.state().mobActive);
}

// Exercise SDL keydown followed by text, with the actual engine tools attached.
void helmSafety(SDL_Window* window, const std::filesystem::path& cache) {
    namespace fs = std::filesystem;
    fs::create_directories(cache);
    chart_api::chart::StorageOptions storage;
    storage.cacheDirectory = cache;
    storage.navigationDatabase = cache / "routes.sqlite";
    Fixture f{window, {window, cache / "mode", storage}};
    f.app.startGps("off");
    f.tap("Autopilot");
    CHECK(f.find("Select pilot") && !f.find("+5"));
    for (auto [w,h] : {std::pair{800,480}, std::pair{360,640}}) {
        SDL_SetWindowSize(window, w, h);
        SDL_Event resize{};
        resize.type = SDL_WINDOWEVENT;
        resize.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
        CHECK(f.app.handle(resize));
        f.app.render();
        f.app.snapshot(cache / ("pilot-" + std::to_string(w) + ".png"));
    }
    SDL_SetWindowSize(window, 800, 480);
    SDL_Event reset{};
    reset.type = SDL_WINDOWEVENT;
    reset.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
    CHECK(f.app.handle(reset));
    f.tap("Close");
    auto key = [&](SDL_Keycode code, Uint16 mods) {
        SDL_Event event{};
        event.type = SDL_KEYDOWN;
        event.key.keysym.sym = code;
        event.key.keysym.mod = mods;
        CHECK(f.app.handle(event));
    };
    auto type = [&] {
        auto* input = dynamic_cast<const uwd::TextInput*>(f.app.controls().focused());
        CHECK(input && f.app.controls().text_request());
        for (std::string value : {"marine.local", "M"}) {
            key(SDLK_a, KMOD_CTRL);
            for (char c : value) {
                key(c == 'M' ? SDLK_m : c, c == 'M' ? KMOD_SHIFT : 0);
                SDL_Event text{};
                text.type = SDL_TEXTINPUT;
                text.text.text[0] = c;
                CHECK(f.app.handle(text));
                SDL_Event up{};
                up.type = SDL_KEYUP;
                CHECK(f.app.handle(up));
            }
            f.app.render();
            CHECK(!f.app.state().mobActive && !::chart::readManOverboard(cache));
            CHECK(f.app.controls().focused() == input && input->text() == value);
        }
    };
    f.tap("Settings");
    f.tap("Boat data");
    f.tap("GNSS");
    f.tap("+ Add device");
    f.tap("GPS service");
    f.tap("✓ Discover automatically");
    auto host = dynamic_cast<const uwd::Container*>(f.find("Host"));
    CHECK(host && !host->children().empty());
    auto at = middle(host->children().front()->bounds());
    f.click(int(at.x), int(at.y));
    type();
    key(SDLK_SPACE, KMOD_CTRL);
    f.app.render();
    CHECK(f.app.state().mobActive);
    eventually(f, [&] { return ::chart::readManOverboard(cache).has_value(); });
    if (std::getenv("BBN_CAPTURE_ALARMS")) {
        auto resize = [&](int w, int h) {
            SDL_SetWindowSize(window, w, h);
            SDL_Event event{};
            event.type = SDL_WINDOWEVENT;
            event.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
            CHECK(f.app.handle(event));
            f.app.render();
        };
        for (auto [w,h] : {std::pair{800,480}, std::pair{360,640}}) {
            resize(w, h);
            for (auto mode : modeNames) {
                f.key(SDLK_d);
                f.tap(mode);
                f.app.monitor();
                f.key(SDLK_F8);
                f.app.render();
                CHECK(f.app.state().panel == Panel::alarms);
                f.app.snapshot(cache / ("alarms-" + std::to_string(w) + "-" + mode + ".png"));
                f.tap("Close");
                f.app.render();
            }
        }
        resize(800, 480);
    }
    f.key(SDLK_ESCAPE);
    f.app.render();
    f.key(SDLK_RETURN);
    f.app.render();
    CHECK(!f.app.state().mobActive);
    eventually(f, [&] { return !fs::exists(cache / "man-overboard"); });

    f.key(SDLK_4);
    f.tap("Source");
    f.click(120, 120);
    type();
    f.key(SDLK_PAUSE);
    f.app.render();
    CHECK(f.app.state().mobActive);
}

void radarReset(SDL_Window* window, const std::filesystem::path& cache) {
    std::filesystem::create_directories(cache);
    // A disconnected provider and a distinct second channel in split mode.
    std::ofstream(cache / "mode.radar") << "http://127.0.0.1:1\nA\n0.65 1 1 B\n";
    chart_api::chart::StorageOptions storage;
    storage.cacheDirectory = cache;
    storage.navigationDatabase = cache / "routes.sqlite";
    Fixture f{window, {window, cache / "mode", storage}};
    f.app.startGps("off");
    f.key(SDLK_4);
    for (auto mode : {"Overlay", "Split"}) {
        f.tap(mode);
        f.key(SDLK_PLUS);
        f.key(SDLK_LEFT);
        f.key(SDLK_q);
        f.app.render();
        auto before = f.app.view();
        f.key(SDLK_r);
        CHECK(f.app.view() == before);
        f.tap("Reset view");
        CHECK(f.app.view() == before);
    }
}

// Run with a Vulkan window under Xvfb. Exercise the boundary between Depot
// controls in the window and tools drawn in the engine's smaller viewport.
void trafficCapture(SDL_Window* window, const std::filesystem::path& cache) {
    std::filesystem::create_directories(cache);
    Launch launch;
    launch.storage.cacheDirectory = cache;
    launch.storage.navigationDatabase = cache / "routes.sqlite";
    launch.equipment.radar = false;
    launch.replay = cache / "contacts.jsonl";
    {
        // Exercise the regular voyage handoff, including decoded distress
        // evidence and a local crossing estimate, without opening a receiver.
        const auto tick = 250000000ull;
        auto box = std::make_unique<vessel::Mailbox>();
        auto frame = std::make_shared<vessel::Snapshot>();
        box->current = frame;
        frame->status = vessel::Status::valid;
        frame->data.now_us = tick;
        auto reading = [&](vessel::Q q, double v, double lon = 0) {
            frame->data.selected[signalk_mini::index_of(q)] = {v, lon, tick, -1, 1, 11, true};
        };
        reading(vessel::Q::Position, 40.66, -74.04);
        reading(vessel::Q::SpeedOverGroundKn, 8);
        reading(vessel::Q::CourseTrueDeg, 0);
        auto add = [&](int mmsi, std::string name, double lat, double lon, vessel::Kind kind, bool stale = false) {
            auto t = std::make_shared<vessel::Target>();
            t->mmsi = mmsi;
            t->name = std::move(name);
            t->details.kind = kind;
            t->details.positionSource = 11;
            t->stale = stale;
            t->position = vessel::TrackPoint{lat, lon, tick - (stale ? 190000000 : 3000000)};
            if (kind == vessel::Kind::mob) {
                t->details.safety = "MOB ACTIVE";
                t->details.safetyUs = tick;
                t->details.status = 14;
            } else {
                t->details.courseUs = t->details.speedUs = tick;
                t->courseDeg = 180;
                t->speedKn = 9;
                t->headingDeg = 190;
            }
            box->traffic.apply({mmsi, t});
        };
        add(972001234, "Beacon", 40.655, -74.028, vessel::Kind::mob);
        add(367123456, "Tern", 40.678, -74.037, vessel::Kind::classA);
        add(367765432, "Luna", 40.661, -74.041, vessel::Kind::classB);
        add(367123400, "Orca", 40.668, -74.06, vessel::Kind::classB, true);
        vessel::Recorder recorder(launch.replay, vessel::maxFile);
        CHECK(recorder.append(*box, vessel::Time::now()));
    }
    for (auto [width, height] : {std::pair{800, 480}, std::pair{360, 640}}) {
        SDL_SetWindowSize(window, width, height);
        SDL_PumpEvents();
        for (const auto* palette : modeNames) {
            std::ofstream(cache / "mode") << palette;
            Fixture f{window, {window, cache / "mode", launch}};
            eventually(f, [&] {
                f.app.monitor();
                return f.app.state().position().has_value();
            });
            f.key(SDLK_1);
            f.tap("Traffic");
            CHECK(f.app.state().panel == Panel::traffic);
            auto capture = [&](std::string scene) {
                f.app.monitor();
                f.app.render();
                f.app.snapshot(cache / (std::to_string(width) + "-" + palette + "-" + scene + ".png"));
            };
            capture("list");
            f.tap("Contact 1");
            CHECK(f.find("Locate"));
            capture("beacon");
            f.tap("List");
            f.tap("Contact 3");
            CHECK(f.find("Locate"));
            capture("approach");
            f.tap("Locate");
            CHECK(f.app.state().panel == Panel::none);
            capture("chart");
            f.key(SDLK_F7);
            f.tap("All sources");
            f.tap("Danger");
            CHECK(f.find("Range") && f.find("AIS only"));
            f.tap("Close");
        }
    }
}

void chartTools(SDL_Window* window, const std::filesystem::path& cache) {
    chart_api::chart::StorageOptions storage;
    storage.cacheDirectory = cache;
    storage.navigationDatabase = cache / "routes.sqlite";
    std::filesystem::create_directories(cache);
    CHECK(!::chart::readManOverboard(cache));
#ifdef HELM_OBJECT_FIXTURE
    storage.featureDatabase = cache / "test-harbours.sqlite";
    writeObjectFixture(storage.featureDatabase);
#endif
    {
        Launch launch{.storage = storage, .equipment = {.radar = false}};
        launch.profile.emplace();
        Fixture f{window, {window, cache / "mode", launch}};
        f.app.startGps("off");
        f.key(SDLK_1);
        f.app.render();
        auto routes = [&] {
            for (const auto& child : f.app.controls().children())
                if (child->readout() == "Routes") return true;
            return false;
        };
        f.key(SDLK_F4);
        CHECK(f.find("Download"));
        f.tap("Wind");
        CHECK(f.find("Air temp"));
        f.tap("Close");
        f.tap("Weather");
        CHECK(f.find("Open offline"));
        f.app.snapshot(cache / "forecast-800.png");
        SDL_SetWindowSize(window, 360, 640);
        SDL_Event resized{};
        resized.type = SDL_WINDOWEVENT;
        resized.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
        CHECK(f.app.handle(resized));
        f.app.render();
        f.app.snapshot(cache / "forecast-360.png");
        f.tap("Close");
        SDL_SetWindowSize(window, 800, 480);
        CHECK(f.app.handle(resized));
        f.app.render();
        f.tap("Traffic");
        f.key(SDLK_F3);
        CHECK(f.app.state().panel == Panel::traffic);
        f.tap("Close");
        f.tap("Objects");
        CHECK(f.app.state().panel == Panel::objects);
        f.tap("Search"); // No name or type
        f.tap("Any type");
        CHECK(f.find("Marinas"));
        f.tap("Search");
#ifdef HELM_OBJECT_FIXTURE
        auto& query = ObjectFixture::objects(f.app);
        CHECK(query.pending);
#endif
        f.key(SDLK_ESCAPE);
        CHECK(f.app.state().panel == Panel::none);
        f.key(SDLK_F3);
        CHECK(f.find("Any type")); // Closed request cannot populate a new panel
#ifdef HELM_OBJECT_FIXTURE
        CHECK(!query.pending && !query.results);
        f.tap("Any type");
        f.tap("Marinas");
        f.tap("Search");
        eventually(f, [&] { return !query.pending; });
        CHECK(query.results && !query.size() && query.message == "No matches");
        f.tap("Close");
        f.key(SDLK_F3);
        f.tap("Any type");
        f.tap("Search");
        eventually(f, [&] { return !query.pending; });
        CHECK(query.size() == 2 && query.location);
        f.tap("Next");
        CHECK(query.index == 1 && query.lines.front().find("Marina") != std::string::npos);
#endif
        f.app.snapshot(cache / "objects-800.png");
        SDL_SetWindowSize(window, 360, 640);
        SDL_Event resize{};
        resize.type = SDL_WINDOWEVENT;
        resize.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
        CHECK(f.app.handle(resize));
        f.app.render();
        f.app.snapshot(cache / "objects-360.png");
#ifdef HELM_OBJECT_FIXTURE
        const auto target = *query.location;
        f.tap("Locate");
        CHECK(f.app.state().panel == Panel::none);
        const auto center = ::chart::toGeographic(f.app.view().center);
        CHECK(std::abs(center.longitude - target.longitude) < .00001);
#else
        f.tap("Close");
#endif
        SDL_SetWindowSize(window, 800, 480);
        CHECK(f.app.handle(resize));
        f.app.render();
        CHECK(routes());
        const auto chart = f.app.layout().chart;
        const ::chart::Point viewport{chart.width, chart.height};
        for (int i = 0; i < 5; ++i) f.key(SDLK_MINUS);
        f.app.render();
        CHECK(::chart::nightShadowStrength(f.app.view(), viewport) > 0);
        CHECK(f.app.nightShadowVisible());
        f.app.snapshot(cache / "world.png");
        for (int i = 0; i < 8; ++i) f.key(SDLK_PLUS);
        f.app.render();
        CHECK(::chart::nightShadowStrength(f.app.view(), viewport) == 0);
        CHECK(!f.app.nightShadowVisible());
        f.app.snapshot(cache / "local.png");
        f.click(31, 134); // Ruler
        f.app.render();
        CHECK(!routes());
        f.key(SDLK_F6);
        CHECK(!f.app.settingsRequested());
        f.key(SDLK_ESCAPE);
        f.app.render();
        CHECK(routes());
        f.click(50, 80); // Routes
        f.app.render();
        CHECK(!routes());
        f.key(SDLK_F3);
        CHECK(f.app.state().panel != Panel::objects);
        f.click(200, 130);
        f.click(380, 130);
        f.key(SDLK_RETURN);
        f.app.render();
        // A press sliding off the header must not create a mark.
        f.mouse(SDL_MOUSEBUTTONDOWN, 750, 24);
        f.mouse(SDL_MOUSEBUTTONUP, 610, 24);
        f.app.render();
        CHECK(!f.app.state().mobActive);
        // A second finger sliding away must not cancel the first MOB press.
        f.touch(SDL_FINGERDOWN, .94f, .05f);
        f.touch(SDL_FINGERDOWN, .94f, .05f, 2);
        f.touch(SDL_FINGERUP, .76f, .05f, 2);
        f.touch(SDL_FINGERUP, .94f, .05f);
        f.app.render();
        CHECK(f.app.state().page == Page::chart && f.app.state().mobActive);
        f.key(SDLK_F3);
        CHECK(f.app.state().panel != Panel::objects && f.app.state().mobActive);
        eventually(f, [&] { return ::chart::readManOverboard(cache).has_value(); });
        auto mark = ::chart::readManOverboard(cache);
        CHECK(mark && !mark->position);
        f.click(310, 130);
        f.app.render();
        eventually(f, [&] { auto m = ::chart::readManOverboard(cache); return m && m->position; });
        auto placed = ::chart::readManOverboard(cache);
        CHECK(placed && placed->position && placed->pressed == mark->pressed);
        f.key(SDLK_PAUSE);
        f.app.render();
        CHECK(::chart::readManOverboard(cache) == placed);
        CHECK(f.app.prepareToClose());
    }
    const auto liveMark = ::chart::readManOverboard(cache);
    for (bool demo : {true, false}) {
        Launch launch{.storage = storage, .demo = demo};
        if (!demo) launch.replay = cache / "missing.jsonl";
        Fixture f{window, {window, cache / "mode", launch}};
        f.app.render();
        CHECK(!f.app.state().mobActive);
        f.key(SDLK_m);
        f.app.render();
        CHECK(f.app.state().mobActive);
    }
    CHECK(::chart::readManOverboard(cache) == liveMark);
    {
        Fixture f{window, {window, cache / "mode", Launch{.storage = storage, .equipment = {.radar = false}}}};
        f.app.startGps("off");
        f.app.render();
        CHECK(f.app.state().mobActive && f.app.state().page == Page::chart);
        f.key(SDLK_ESCAPE);
        f.app.render();
        CHECK(::chart::readManOverboard(cache));
        f.key(SDLK_RETURN);
        f.app.render();
        eventually(f, [&] { return !std::filesystem::exists(cache / "man-overboard"); });
        CHECK(!f.app.state().mobActive);

        // A changing fix between down and up must not move the emergency mark.
        gpsd::Report report{gpsd::Status::valid};
        report.expires = gpsd::Clock::now() + gpsd::lifetime;
        report.fix.position = chart_api::chart::GeoPosition{42, -71};
        report.fix.fix = chart_api::chart::FixQuality::standard;
        f.app.receive(report);
        f.mouse(SDL_MOUSEBUTTONDOWN, 750, 24);
        report.fix.position->latitude = 43;
        f.app.receive(report);
        f.mouse(SDL_MOUSEBUTTONUP, 750, 24);
        f.app.render();
        eventually(f, [&] { return ::chart::readManOverboard(cache).has_value(); });
        const auto mark = ::chart::readManOverboard(cache);
        CHECK(mark && mark->position && mark->position->latitude == 42);
    }
}
#endif

void startupOptions(SDL_Window* window) {
    using namespace std::literals;
    CHECK(parseLaunch(std::array{"--shallow-metres=2.5"sv}).alarmOverrides[alarms::Limits::depth] == 2.5);
    const auto defaults = parseLaunch({});
    CHECK(!defaults.fullscreen && defaults.page == Page::home);
    const auto replay = parseLaunch(std::array{"--replay=test.jsonl"sv});
    CHECK(!replay.equipment.radar && !replay.equipment.autopilot && replay.replay == "test.jsonl");
    CHECK(parseLaunch(std::array{"--record"sv, "test.jsonl"sv}).record == "test.jsonl");
    CHECK(parseLaunch(std::array{"--fullscreen"sv}).page == Page::home);
    CHECK(parseLaunch(std::array{"--page=numeric"sv}).page == Page::data);

    auto checkPage = [&](const Launch& launch, Page page, bool fullscreen) {
        CHECK(launch.fullscreen == fullscreen);
        Fixture f{window, {window, "test-mode", launch}};
        CHECK(f.app.render());
        CHECK(f.app.state().page == page);
        CHECK(!f.app.layout().chart.empty());
        CHECK(f.app.layout().instruments.empty() == (page == Page::chart));
        f.key(SDLK_ESCAPE);
        CHECK(f.app.state().page == Page::home);
    };
    checkPage(parseLaunch(std::array{"--page"sv, "chart"sv}), Page::chart, false);
    checkPage(parseLaunch(std::array{"--fullscreen"sv, "--page=gauges"sv}), Page::gauges, true);
    checkPage(parseLaunch(std::array{"--page"sv, "data"sv, "--demo"sv, "--no-wind"sv}), Page::data, false);

    for (auto option : {"--page"sv, "--page="sv, "--page=unknown"sv, "--fullscreen=false"sv}) {
        bool rejected = false;
        try {
            parseLaunch(std::array{option});
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        CHECK(rejected);
    }
}

void instrumentLayouts(SDL_Window* window) {
    using vessel::Q;
    using dashboard::Layout;
    namespace fs = std::filesystem;
    const fs::path path = "panel-mode.instruments.json";
    fs::remove(path);
    fs::remove("panel-mode");
    CHECK(Layout::load(path) == Layout{});
    for (auto gauges : {"[]", "[\"bad\"]", "[\"sog\",\"sog\"]", "[\"hdop\"]",
                        "[\"sog\",\"cog\",\"depth\",\"aws\",\"hdm\"]"}) {
        std::ofstream(path) << R"({"version":1,"numbers":["cog"],"gauges":)" << gauges << "}";
        CHECK(!Layout::load(path));
    }
    std::ofstream(path) << "{";
    CHECK(!Layout::load(path));
    fs::remove(path);
    auto capture = [&](Fixture& f, const char* file) {
        f.app.render();
        if (std::getenv("BBN_CAPTURE_INSTRUMENTS")) CHECK(SDL_SaveBMP(SDL_GetWindowSurface(window), file) == 0);
    };
    auto numeric = [](Fixture& f) {
        std::vector<std::string> values;
        f.app.render();
        for (auto& child : f.app.controls().children()) {
            if (!dynamic_cast<uwd::NumericDisplay*>(child.get())) continue;
            auto box = child->bounds(), panel = f.app.layout().instruments;
            CHECK(box.x >= panel.x && box.y >= panel.y && box.right() <= panel.right() &&
                  box.bottom() <= panel.bottom() && box.width > 90 && box.height > 48);
            values.emplace_back(child->readout());
        }
        return values;
    };
    Layout saved;
    {
        Fixture f{window, {window, "panel-mode"}};
        f.tap("Settings");
        f.tap("Instruments");
        CHECK(f.app.state().panel == Panel::instruments);
        f.tap("Move down 1");
        f.tap("Change 2");
        capture(f, "instrument-picker.bmp");
        f.tap("True heading");
        f.tap("+ Add gauge");
        f.tap("Depth");
        f.tap("+ Add gauge");
        f.tap("Rate of turn");
        CHECK(!f.find("+ Add gauge"));
        f.tap("Numbers");
        f.tap("Move up 3");
        f.tap("Move up 2");
        f.tap("Change 4");
        f.tap("Speed through water");
        f.tap("+ Add reading");
        f.tap("Magnetic heading");
        f.tap("+ Add reading");
        f.tap("Apparent wind angle");
        CHECK(!f.find("+ Add reading"));
        capture(f, "instrument-layout.bmp");
        f.tap("Save");
        CHECK(f.app.state().panel == Panel::none);
        saved.gauges = {Q::ApparentWindKn, Q::HeadingTrueDeg, Q::DepthTransducerM, Q::RateOfTurnDegS};
        saved.numbers = {Q::DepthTransducerM, Q::SpeedOverGroundKn, Q::CourseTrueDeg,
                         Q::SpeedThroughWaterKn, Q::HeadingMagneticDeg, Q::ApparentWindDeg};
        CHECK(Layout::load(path) == saved);
        f.key(SDLK_2);
        CHECK(f.find("12.6 kn") && f.find("8.2"));
        CHECK(f.find("−12.0 °/min"));
        capture(f, "instrument-gauges.bmp");
        f.key(SDLK_3);
        const std::vector<std::string> expected{"DEPTH 8.2 m", "SOG 6.4 kn", "COG 038 °T",
                                                "STW 5.8 kn", "HEADING 049 °M", "AWA 42 °"};
        CHECK(numeric(f) == expected);
        capture(f, "instrument-numbers.bmp");
        f.resize(360, 640);
        CHECK(numeric(f) == expected);
        capture(f, "instrument-portrait.bmp");
        f.tap("DEPTH 8.2 m");
        CHECK(f.app.state().panel == Panel::instruments);
        f.tap("Remove 6");
        f.tap("+ Add reading");
        f.tap("Next");
        f.key(SDLK_ESCAPE);
        f.tap("Defaults");
        f.tap("Cancel");
        CHECK(numeric(f) == expected && Layout::load(path) == saved);
        f.resize(800, 480);
    }
    {
        Launch launch{.equipment = {.windSensor = false, .speedThroughWater = false, .compass = false},
                      .page = Page::data};
        Fixture f{window, {window, "panel-mode", launch}};
        auto values = numeric(f);
        CHECK(values.size() == 3 && values.front() == "DEPTH 8.2 m");
        f.tap("SOG 6.4 kn");
        f.tap("Change 1");
        CHECK(!f.find("True heading") && !f.find("Apparent wind") && !f.find("Speed through water"));
        f.tap("Back");
        f.tap("Cancel");
        CHECK(Layout::load(path) == saved);
    }
    {
        Fixture f{window, {window, "panel-mode"}};
        f.key(SDLK_3);
        CHECK(numeric(f).size() == 6);
        f.tap("SOG 6.4 kn");
        f.tap("Defaults");
        f.tap("Save");
        CHECK(numeric(f).size() == 4);
        CHECK(Layout::load(path)->gauges == saved.gauges);
        f.app.receive({gpsd::Status::noFix});
        CHECK(f.find("SOG —") && f.find("APP WIND —") && f.find("DEPTH —"));
    }
    Layout alternate{{Q::TrueWindKn, Q::RollDeg, Q::PitchDeg, Q::SpeedThroughWaterKn},
                     {Q::TrueWindKn, Q::TrueWindAngleDeg, Q::TrueWindDeg, Q::TrueWindDirectionMagneticDeg,
                      Q::RateOfTurnDegS, Q::PitchDeg}};
    CHECK(alternate.save(path));
    {
        Fixture f{window, {window, "panel-mode"}};
        f.key(SDLK_2);
        CHECK(f.find("9.1 kn") && f.find("−7.5°") && f.find("5.8"));
        f.key(SDLK_3);
        const std::vector<std::string> wind{"TRUE WIND 9.1 kn", "TWA 68 °", "WIND DIR 105 °T",
                                            "WIND DIR 117 °M", "TURN −12.0 °/min", "PITCH 2.8 °"};
        CHECK(numeric(f) == wind);
    }
    alternate.gauges = {Q::HeadingMagneticDeg, Q::CourseTrueDeg};
    alternate.numbers = {Q::HorizontalAccuracyM, Q::Hdop, Q::SatellitesUsed, Q::VerticalSpeedMs, Q::RollDeg};
    CHECK(alternate.save(path));
    {
        Fixture f{window, {window, "panel-mode"}};
        f.key(SDLK_2);
        CHECK(f.find("049°") && f.find("38"));
        f.key(SDLK_3);
        const std::vector<std::string> fix{"GNSS ACC 2.4 m", "HDOP 0.9", "SAT USED 12",
                                           "VERT SPD 0.2 m/s", "ROLL −7.5 °"};
        CHECK(numeric(f) == fix);
    }
    fs::remove(path);
}

void liveInstruments(SDL_Window* window, int port) {
    using namespace std::chrono_literals;
    using vessel::Q;
    vessel::Preferences p;
    p.inputs.push_back({{11, vessel::Protocol::nmea0183, vessel::Transport::tcp,
                         "127.0.0.1", port, 100, false, -150}, true});
    CHECK(p.save("test-mode.connections.json"));
    Fixture f{window};
    f.app.startGps("off");
    f.key(SDLK_2);
    const auto& state = f.app.state();
    auto wait = [&](auto ready) {
        auto until = vessel::Clock::now() + 8s;
        do {
            f.app.render();
            if (ready()) return;
            SDL_Delay(10);
        } while (vessel::Clock::now() < until);
        CHECK(false);
    };
    wait([&] {
        return state.position() && state.depth() && state.wind(Q::ApparentWindKn) &&
               state.readings->value(Q::HeadingMagneticDeg);
    });
    CHECK(state.position()->latitude == 48 && state.speed() == 8.5);
    CHECK(state.gps->fix.headingMagnetic == 91.5 && state.gps->fix.headingTrue);
    CHECK(state.readings->heading().derived && state.gps->fix.magneticVariation);
    CHECK(std::abs(*state.gps->fix.headingTrue - 91.5 - *state.gps->fix.magneticVariation) < .001);
    CHECK(state.depth() == 11 && state.readings->value(Q::DepthTransducerM) == 12.5);
    auto checkWind = [&] {
        for (auto& child : f.app.controls().children()) {
            if (auto* gauge = dynamic_cast<uwd::WindAngleGauge*>(child.get())) {
                CHECK(gauge->speed_reading().value == state.wind(Q::ApparentWindKn));
                return;
            }
        }
        CHECK(false);
    };
    checkWind();
    f.key(SDLK_3);
    f.app.render();
    CHECK(state.page == Page::data && std::abs(*state.wind(Q::ApparentWindKn) - 12.2) < .001);
    CHECK(f.find("BELOW KEEL 11.0 m") && f.find("SOG 8.5 kn") && f.find("APP WIND 12.2 kn"));
    std::puts("live");
    std::fflush(stdout);
    wait([&] { return !state.wind(Q::ApparentWindKn); });
    CHECK(!state.wind(Q::ApparentWindDeg));
    CHECK(f.find("APP WIND —"));
    f.key(SDLK_2);
    f.app.render();
    checkWind();
    wait([&] { return !state.position() && !state.depth(); });
    CHECK(!state.speed() && !state.course() && !state.gps->fix.headingMagnetic);
    f.key(SDLK_3);
    f.app.render();
    CHECK(!state.depth() && !state.speed() && !state.wind(Q::ApparentWindKn));
}

void antennaPlacement() {
    Placement p;
    p.length = 12;
    p.beam = 4;
    p.scale = .3048;
    CHECK(p.offsets() == vessel::Antenna{});
    p.fields[0].digits = "10";
    CHECK(!p.offsets());
    p.fields[1].digits = "1";
    p.fields[1].negative = true;
    p.fields[2].digits = "0";
    auto a = p.offsets();
    CHECK(a && std::abs(*a->forward - 2.952) < 1e-8 && a->starboard == -.3048 && a->elevation == 0);
    p.fields[0].negative = true;
    p.fields[2].digits = "10";
    p.fields[2].negative = true;
    CHECK(std::abs(*p.offsets()->forward + 2.952) < 1e-8 && p.offsets()->elevation == -3.048);
    p.set(0, 7.123456);
    p.set(1, 0.);
    p.set(2, {});
    CHECK(p.outside(*p.offsets()) && std::abs(*p.offsets()->forward - 7.123456) < 1e-8);
    CHECK(!p.offsets()->elevation);
    for (auto bad : {"1.2.3", "-1", "nan", "inf", "1e2", "1 m"}) {
        p.fields[1].digits = bad;
        CHECK(!p.offsets());
    }
}

void receiverSettings(SDL_Window* window) {
    constexpr auto path = "test-antenna.connections.json";
    vessel::Preferences saved;
    saved.inputs = {{{11, vessel::Protocol::ubx, vessel::Transport::tcp, "localhost", 5001}, false, "Roof"}};
    CHECK(saved.save(path));
    Launch launch;
#ifndef CHART_API_CHART_CAMERA_ONLY
    auto& profile = launch.profile.emplace();
    profile.data["setup"]["completed"] = true;
    profile.data["units"]["dimensions"] = "ft";
    profile.data["vessel"] = {{"lengthMeters", 12}, {"beamMeters", 4}, {"draftMeters", 1.25},
                              {"antennaForwardMeters", 5}, {"antennaStarboardMeters", 1},
                              {"antennaElevationMeters", 4}};
#endif
    Fixture f{window, {window, "test-antenna", launch}};
    f.resize(800, 480);
    CHECK(!f.app.vesselGeometry().antennaForwardMeters && !f.app.vesselGeometry().antennaElevationMeters);
    f.click(540, 360);
    f.tap("Boat data");
    f.tap("Connections");
    f.tap("Roof");
    f.tap("Antenna position");
    f.tap("Roof");
    f.resize(360, 640);
    f.tap("Center");
#ifndef CHART_API_CHART_CAMERA_ONLY
    CHECK(f.app.vesselGeometry().draftMeters == 1.25);
    CHECK(f.find("Longitudinal (ft)") && f.find("From bow"));
    const auto* deck = f.find("GNSS antenna diagram");
    CHECK(deck);
    auto c = middle(deck->bounds());
    f.mouse(SDL_MOUSEBUTTONDOWN, int(c.x), int(c.y));
    f.mouse(SDL_MOUSEMOTION, int(c.x + 8), int(c.y + 20));
    f.mouse(SDL_MOUSEBUTTONUP, int(c.x + 8), int(c.y + 20));
    CHECK(f.find("From stern"));
#else
    CHECK(f.find("Longitudinal (m)") && f.find("Forward"));
#endif
    f.tap("Save");
    auto after = vessel::Preferences::load(path);
    CHECK(after && !after->inputs.front().enabled && after->antennas.size() == 1);
    auto a = after->antenna({11});
#ifndef CHART_API_CHART_CAMERA_ONLY
    CHECK(a.forward && *a.forward < 0 && a.starboard && *a.starboard > 0);
#else
    CHECK(a.forward == 0 && a.starboard == 0);
#endif
    CHECK(!f.app.vesselGeometry().antennaForwardMeters);
    f.resize(800, 480);
    f.tap("Back");
    f.tap("GPS service");
    f.tap("Antenna position");
    auto first = vessel::gpsdReceiver("localhost", "/dev/ttyACM0");
    auto second = vessel::gpsdReceiver("localhost", "/dev/ttyACM1");
    auto title = "GPS service · " + first.identity;
    CHECK(!f.find(title));
    gpsd::Report report{gpsd::Status::valid};
    report.fix.position = chart_api::chart::GeoPosition{42, -71};
    report.fix.fix = chart_api::chart::FixQuality::standard;
    report.expires = gpsd::Clock::now() + std::chrono::minutes(1);
    report.receiver = first;
    f.app.receive(report);
    f.tap(title); // A fix arrived while the list was already open.
    f.tap("Center");
    report.receiver = second;
    f.app.receive(report);
    f.tap("Save");
    after = vessel::Preferences::load(path);
    CHECK(after && after->antenna(first).forward == 0 && !after->antenna(second).forward);
    CHECK(!f.app.vesselGeometry().antennaForwardMeters);
    CHECK(f.find("GPS service · " + second.identity));
    std::filesystem::remove(path);
}

void boatData(SDL_Window* window, int first, int second) {
    using namespace std::chrono_literals;
    using namespace helm::vessel;
    constexpr auto path = "test-mode.connections.json";
    Preferences p;
    p.gpsd = "off";
    p.inputs = {{{11, Protocol::nmea0183, Transport::tcp, "127.0.0.1", first, 50}, true, "Helm GPS"},
                {{12, Protocol::nmea0183, Transport::tcp, "127.0.0.1", second, 20}, true, "Cabin GPS"}};
    p.antennas[{11}] = {2.25, -.75, 3.5};
    CHECK(p.save(path));
    Fixture f{window};
    f.resize(800, 480);
    f.app.startGps("off");
    const auto& state = f.app.state();
    auto wait = [&](auto predicate) {
        auto until = Clock::now() + 5s;
        do {
            f.app.render();
            if (predicate()) return;
            SDL_Delay(20);
        } while (Clock::now() < until);
        CHECK(false);
    };
    auto capture = [&](const char* name) {
        f.app.render();
        if (auto directory = std::getenv("TEST_CAPTURE_DIR")) {
            auto file = std::filesystem::path(directory) / name;
            CHECK(SDL_SaveBMP(SDL_GetWindowSurface(window), file.string().c_str()) == 0);
        }
    };
    wait([&] { return state.position() && state.position()->latitude == 48 && state.depth() == 5.; });
    f.click(540, 360);
    f.tap("Boat data");
    wait([&] { return state.readings->heading().derived && state.wind(Q::ApparentWindKn); });
    CHECK(!boat::summary(Device::speed, p, state, Clock::now(), 0).receiver);
    CHECK(!boat::summary(Device::ais, p, state, Clock::now(), 0).receiver);
    CHECK(boat::summary(Device::heading, p, state, Clock::now(), 0).derived);
    capture("connections-live-Day.bmp");
    f.tap("Heading / AHRS / INS");
    wait([&] { return state.readings->eligible(12, Q::HeadingMagneticDeg); });
    capture("connections-heading-Day.bmp");
    CHECK(!f.find("Antenna position"));
    CHECK(!f.find("True heading") && !f.find("Magnetic heading"));
    f.tap("Cancel");
    auto row = f.find("GNSS");
    CHECK(row);
    f.touch(SDL_FINGERDOWN, .5f, .31f);
    SDL_Delay(200);
    f.app.render();
    CHECK(f.find("GNSS") == row);
    f.touch(SDL_FINGERUP, .5f, .31f);
    wait([&] { return state.readings->eligible(12, Q::Position); });
    auto hull = [&] { return f.app.vesselGeometry(); };
    CHECK(hull().antennaForwardMeters == 2.25 && hull().antennaStarboardMeters == -.75 &&
          hull().antennaElevationMeters == 3.5);
    f.tap("Antenna position");
    f.tap("Helm GPS");
    f.tap("Clear");
    f.tap("Cancel");
    CHECK(hull().antennaForwardMeters == 2.25);
    f.tap("Cabin GPS");
    f.tap("Center");
    f.tap("Above waterline");
    CHECK(f.find("Below waterline"));
    auto height = f.find("Elevation (m)");
    CHECK(height);
    auto box = height->bounds();
    f.click(int(box.x + box.width * .5), int(box.y + 22));
    SDL_Event input{};
    input.type = SDL_TEXTINPUT;
    SDL_strlcpy(input.text.text, "0.45", sizeof input.text.text);
    CHECK(f.app.handle(input));
    f.key(SDLK_ESCAPE);
    capture("connections-antenna-Day.bmp");
    f.tap("Save");
    auto placed = Preferences::load(path);
    CHECK(placed && placed->antenna({12}).elevation == -.45 && placed->antenna({12}).forward == 0.);
    CHECK(placed->antenna({11}).elevation == 3.5 && hull().antennaElevationMeters == 3.5);
    f.tap("Back");
    wait([&] { return state.readings->eligible(12, Q::Position); });
    f.tap("Cabin GPS");
    capture("connections-prefer-Day.bmp");
    CHECK(state.position()->latitude == 48);
    f.tap("Review preference");
    f.tap("Cancel");
    CHECK(Preferences::load(path)->preferred[Device::gnss] == 0);
    f.tap("Cancel");
    f.tap("Depth sounder");
    f.tap("Depth reference");
    f.tap("Below keel");
    auto field = f.find("Sensor above keel (m)");
    CHECK(field);
    auto b = field->bounds();
    f.click(int(b.right() - 30), int(b.y + 20));
    SDL_Event text{};
    text.type = SDL_TEXTINPUT;
    SDL_strlcpy(text.text.text, "0.8", sizeof text.text.text);
    CHECK(f.app.handle(text));
    f.key(SDLK_ESCAPE);
    capture("connections-depth-Day.bmp");
    CHECK(state.depth() == 5.);
    f.tap("Review correction");
    f.tap("Save & reconnect");
    auto saved = Preferences::load(path);
    CHECK(saved && saved->inputs[0].input.depthOffsetCm == -80 && saved->inputs[1].input.depthOffsetCm == 0);
    wait([&] { return state.depth() == 4.2; });
    f.tap("Back");
    f.tap("Depth sounder");
    f.tap("Depth reference");
    f.tap("Below surface");
    std::ofstream("drop-helm") << "drop";
    wait([&] { return state.depth() == 6.5 && state.position() && state.position()->latitude == 49; });
    CHECK(hull().antennaForwardMeters == 0 && hull().antennaStarboardMeters == 0 &&
          hull().antennaElevationMeters == -.45);
    f.tap("Review correction");
    CHECK(f.find("Review correction") && !f.find("Save & reconnect"));
    CHECK(Preferences::load(path)->inputs[0].input.depthOffsetCm == -80);
    f.tap("Cancel");
    f.tap("Cancel");
    std::filesystem::remove("drop-helm");
    wait([&] { return state.position() && state.position()->latitude == 48; });
    CHECK(hull().antennaForwardMeters == 2.25);
    f.tap("GNSS");
    wait([&] { return state.readings->eligible(12, Q::Position); });
    f.tap("Cabin GPS");
    f.tap("Review preference");
    f.tap("Save & reconnect");
    saved = Preferences::load(path);
    CHECK(saved && saved->inputs[0].input.priority == 50 && saved->inputs[1].input.priority == 20);
    CHECK(saved->preferred[Device::gnss] == 12 && !saved->preferred[Device::depth]);
    wait([&] {
        auto firstLink = state.readings ? state.readings->health(11) : nullptr;
        return firstLink && firstLink->messages && state.position() && state.position()->latitude == 49 &&
               state.depth() == 4.2 && state.readings->data[Q::HeadingMagneticDeg].source == 11 &&
               state.readings->data[Q::ApparentWindKn].source == 11 &&
               state.readings->data[Q::SpeedOverGroundKn].source == 12 &&
               state.readings->data[Q::CourseTrueDeg].source == 12;
    });
    CHECK(hull().antennaElevationMeters == -.45);
    f.tap("GNSS");
    wait([&] { return state.readings->eligible(11, Q::Position); });
    f.tap("Automatic");
    f.tap("Review preference");
    f.tap("Save & reconnect");
    wait([&] {
        auto backup = state.readings ? state.readings->health(12) : nullptr;
        return backup && backup->messages && state.position() && state.position()->latitude == 48 &&
               state.depth() == 4.2;
    });
    CHECK(!Preferences::load(path)->preferred[Device::gnss]);
    CHECK(hull().antennaForwardMeters == 2.25);
    f.tap("GNSS");
    f.tap("Antenna position");
    f.tap("Helm GPS");
    f.tap("Clear");
    f.tap("Save");
    CHECK(!hull().antennaForwardMeters && !hull().antennaStarboardMeters && hull().antennaElevationMeters == 3.5);
    CHECK(state.position() && state.position()->latitude == 48);
    f.app.receive({});
    CHECK(!hull().antennaElevationMeters);
}

void voyage(SDL_Window* window) {
    using namespace std::literals;
    auto file = "test-voyage.jsonl";
    std::filesystem::remove(file);
    {
        auto launch = parseLaunch(std::array{"--demo"sv, "--record=test-voyage.jsonl"sv});
        Fixture f{window, {window, "test-mode", launch}};
        CHECK(f.app.render());
    }
    auto launch = parseLaunch(std::array{"--replay=test-voyage.jsonl"sv});
    Fixture f{window, {window, "test-mode", launch}};
    const auto& state = f.app.state();
    for (int i = 0; i < 200 && !state.position(); ++i) {
        SDL_Delay(5);
        f.app.render();
    }
    CHECK(state.replay && state.gps && state.position() && state.speed() == 6.4);
    f.click(470,360);
    CHECK(state.panel == Panel::settings);
    f.tap("Voyage replay");
    CHECK(state.panel == Panel::playback);
    f.click(300,250);
    f.click(500,250);
    f.app.render();
    if (std::getenv("BBN_CAPTURE_CONNECTIONS"))
        CHECK(SDL_SaveBMP(SDL_GetWindowSurface(window), "voyage.bmp") == 0);
    f.click(280,320);
    f.click(300,250);
    f.click(520,320);
    CHECK(state.panel == Panel::none);
}

void noRadar(SDL_Window* window) {
    using namespace std::literals;
    const auto launch = parseLaunch(std::array{"--demo"sv, "--no-radar"sv});
    CHECK(launch.demo && launch.equipment == Equipment{.radar = false});
    Fixture f{window, {window, "test-mode", launch}};
    CHECK(f.app.render());
    for (const auto& child : f.app.controls().children()) CHECK(child->readout() != "Radar");
    f.key(SDLK_4);
    f.click(740, 80);
    CHECK(f.app.state().page == Page::home);
    f.key(SDLK_1);
    f.key(SDLK_4);
    CHECK(f.app.state().page == Page::chart);
}

void hardwareOptions(SDL_Window* window) {
    using namespace std::literals;
    const auto defaults = parseLaunch({}).equipment;
    CHECK(defaults.autopilot && defaults.windSensor && defaults.speedThroughWater && defaults.compass &&
          defaults.attitude && defaults.engineRpm && defaults.oilPressure && defaults.radar && defaults.fuelGauge);
    CHECK(parseLaunch(std::array{"--no-wind"sv}).equipment == Equipment{.windSensor = false});
    CHECK(parseLaunch(std::array{"--no-stw"sv}).equipment == Equipment{.speedThroughWater = false});
    CHECK(parseLaunch(std::array{"--no-heading"sv}).equipment == Equipment{.compass = false});
    CHECK(parseLaunch(std::array{"--no-rpm"sv}).equipment == Equipment{.engineRpm = false});
    CHECK(parseLaunch(std::array{"--no-fuel"sv}).equipment == Equipment{.fuelGauge = false});
    for (auto option : {"--no-gps"sv, "--no-gpsd"sv, "--no-autopilot=false"sv}) {
        bool rejected = false;
        try {
            parseLaunch(std::array{option});
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        CHECK(rejected);
    }

    const auto launch = parseLaunch(std::array{"--no-autopilot"sv, "--no-wind-sensor"sv, "--no-speed-through-water"sv,
                                               "--no-compass"sv, "--no-attitude"sv, "--no-engine-rpm"sv,
                                               "--no-oil-pressure"sv, "--no-radar"sv, "--no-fuel-gauge"sv});
    Fixture f{window, {window, "test-mode", launch}};
    const auto& state = f.app.state();
    const auto& eq = state.equipment;
    using vessel::Device;
    CHECK(!boat::installed(Device::autopilot, eq) && !boat::installed(Device::speed, eq));
    CHECK(!boat::installed(Device::wind, eq) && !boat::installed(Device::heading, eq));
    auto partial = eq;
    partial.attitude = true;
    CHECK(boat::installed(Device::heading, partial));
    CHECK(!eq.autopilot && !eq.windSensor && !eq.speedThroughWater && !eq.compass && !eq.attitude &&
          !eq.engineRpm && !eq.oilPressure && !eq.radar && !eq.fuelGauge);
    CHECK(f.app.render());
    for (const auto& child : f.app.controls().children())
        CHECK(child->readout() != "Autopilot" && child->readout() != "Radar");
    for (int i = 0; i < 4; ++i) f.key(SDLK_TAB);
    CHECK(f.app.controls().focused() && f.app.controls().focused()->readout() == "Anchor Watch");
    f.key(SDLK_RETURN);
    CHECK(state.panel == Panel::anchor);
    f.key(SDLK_ESCAPE);

    auto checkSpeedOnly = [&] {
        int gauges = 0;
        for (const auto& child : f.app.controls().children()) {
            if (auto* gauge = dynamic_cast<uwd::CircularGauge*>(child.get())) {
                ++gauges;
                CHECK(gauge->bounds() == f.app.layout().instruments);
                CHECK(gauge->displayed_value() == state.speed());
            }
        }
        CHECK(gauges == 1);
    };
    f.key(SDLK_2);
    CHECK(f.app.render());
    checkSpeedOnly();
    gpsd::Report report{gpsd::Status::valid};
    report.expires = gpsd::Clock::now() + gpsd::lifetime;
    report.fix.position = chart_api::chart::GeoPosition{42, -71};
    report.fix.fix = chart_api::chart::FixQuality::standard;
    report.fix.speedOverGroundKnots = 7;
    report.fix.courseOverGroundTrue = 83;
    report.fix.headingTrue = 90;
    report.fix.headingMagnetic = 89;
    f.app.receive(report);
    CHECK(state.position() == report.fix.position && state.speed() == 7 && state.course() == 83);
    CHECK(!state.gps->fix.headingTrue && !state.gps->fix.headingMagnetic);
    f.resize(360, 640);
    checkSpeedOnly();
    f.key(SDLK_3);
    CHECK(f.app.render());
    f.key(SDLK_HOME);
    f.click(120, 420);
    CHECK(state.panel == Panel::anchor);
    f.key(SDLK_ESCAPE);
    f.click(240, 540);
    CHECK(state.panel == Panel::power);
    f.key(SDLK_ESCAPE);
    f.resize(800, 480);
}

void chartStorage() {
    using namespace std::literals;
    std::ofstream("test-profile.json") << R"({"setup":{"completed":true},"storage":{"packDirectory":"saved packs"}})";
    const auto saved = parseLaunch(std::array{"--config=test-profile.json"sv});
    CHECK(saved.storage.packDirectory == "saved packs");
    CHECK(parseLaunch(std::array{"--skip-setup"sv}).skipSetup);
#ifndef CHART_API_CHART_CAMERA_ONLY
    CHECK(saved.profile && saved.profile->complete() && !saved.packsOverride);
    CHECK(parseLaunch(std::array{"--setup"sv}).setup);
    bool rejected = false;
    try {
        parseLaunch(std::array{"--setup"sv, "--skip-setup"sv});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    CHECK(rejected);
#endif
    CHECK(saved.storage.cacheDirectory.empty());
    const auto custom = parseLaunch(std::array{"--demo"sv, "--cache-dir"sv, "viewer cache"sv,
                                              "--config"sv, "test-profile.json"sv, "--packs-dir=other"sv});
    CHECK(custom.demo && custom.storage.cacheDirectory == "viewer cache");
    CHECK(custom.storage.packDirectory == "other");
    std::ofstream("test-profile.json") << R"({"setup":{"completed":true},"storage":{"packDirectory":42}})";
    const auto malformed = parseLaunch(std::array{"--config=test-profile.json"sv});
    CHECK(malformed.storage.packDirectory.empty());
#ifndef CHART_API_CHART_CAMERA_ONLY
    CHECK(!malformed.profile);
#endif
    std::ofstream("test-profile.json") << "{";
    CHECK(parseLaunch(std::array{"--config=test-profile.json"sv}).storage.packDirectory.empty());
    std::filesystem::remove("test-profile.json");
}

#ifndef CHART_API_CHART_CAMERA_ONLY
void cachedStartup(SDL_Window* window) {
    namespace fs = std::filesystem;
    chart_api::chart::StorageOptions storage;
    storage.cacheDirectory = "test-viewer-cache";
    const auto& cache = storage.cacheDirectory;
    fs::create_directories(cache / "noaa");
    std::ofstream(cache / "noaa/catalog-v1.txt") << "NOAA-ENC-COVERAGE-1 0\n";
    std::ofstream(cache / "last-noaa-view") << "NOAA-INTERACTIVE-VIEW-2\n100 200 123 15 10 0\n";
    for (bool radar : {false, true}) {
        Fixture f{window, {window, "test-mode", storage}};
        auto& app = f.app;
        app.startGps("off");
        const auto saved = app.view();
        CHECK(saved.center.x == 100 && saved.center.y == 200 && saved.metersPerPixel == 123);
        CHECK(saved.rotation == 15 && saved.tilt == 10 && !app.state().position());
        gpsd::Report report{gpsd::Status::valid};
        report.expires = gpsd::Clock::now() + gpsd::lifetime;
        report.fix.position = chart_api::chart::GeoPosition{42, -71};
        report.fix.fix = chart_api::chart::FixQuality::standard;
        if (radar) f.key(SDLK_4);
        app.receive(report);
        if (radar) {
            CHECK(app.state().page == Page::radar && app.view() == saved);
            f.key(SDLK_1);
        }
        CHECK(app.view().center != saved.center && app.view().metersPerPixel == initialScale);
    }
    fs::remove(cache / "last-noaa-view");
    fs::remove(cache / "noaa/catalog-v1.txt");
    fs::remove(cache / "noaa");
    {
        Helm app(window, "test-mode", storage);
        app.startGps("off");
        CHECK(::chart::usesWorldOverview(app.view(), {800, 480}));
    }
    fs::remove(cache);
}
#endif

void zoomRange(Fixture& f) {
    auto& app = f.app;
    const auto initial = app.view();
    const auto r = app.layout().chart;
    for (int i = 0; i < 16; ++i) f.key(SDLK_MINUS);
    const auto world = app.view();
    CHECK(::chart::usesWorldOverview(world, {r.width, r.height}));
    CHECK(world.metersPerPixel == ::chart::worldWidth / std::max(r.width, r.height));
    f.key(SDLK_MINUS);
    CHECK(app.view() == world);
    CHECK(app.render());
    for (int i = 0; i < 24; ++i) f.key(SDLK_PLUS);
    CHECK(app.view().metersPerPixel == ::chart::minimumViewMetresPerPixel);
    f.key(SDLK_r);
    CHECK(app.view() == initial);
}

void chartGestures(Fixture& f) {
    auto& app = f.app;
    const auto initial = app.view();
    const auto r = app.layout().chart;
    auto rightDrag = [&](int x, int y) {
        f.mouse(SDL_MOUSEBUTTONDOWN, x, y, 0, SDL_BUTTON_RIGHT);
        f.mouse(SDL_MOUSEMOTION, x + 80, y - 49, 0, SDL_BUTTON_RIGHT);
        f.mouse(SDL_MOUSEBUTTONUP, x + 80, y - 49, 0, SDL_BUTTON_RIGHT);
    };
    rightDrag(765, 80); // Reset button.
    CHECK(app.view() == initial);
    rightDrag(200, 200);
    CHECK(app.view().rotation == 18 && app.view().tilt == 11.25);
    CHECK(app.view().center == initial.center);
    f.click(765, 80);
    CHECK(app.view() == initial);
    f.key(SDLK_e);
    f.key(SDLK_e, true);
    f.key(SDLK_q);
    f.key(SDLK_w);
    f.key(SDLK_w, true);
    f.key(SDLK_s);
    CHECK(app.view().rotation == 15 && app.view().tilt == 5);
    for (int i = 0; i < 20; ++i) f.key(SDLK_w, true);
    CHECK(app.view().tilt == ::chart::maximumViewTilt);
    f.key(SDLK_r);
    CHECK(app.view() == initial);

    f.touch(SDL_FINGERDOWN, .25f, .5f, 1);
    f.touch(SDL_FINGERDOWN, .5f, .5f, 2);
    f.touch(SDL_FINGERDOWN, .75f, .5f, 3);
    for (int i = 1; i <= 3; ++i) f.touch(SDL_FINGERMOTION, .25f * i + .125f, .375f, i);
    auto oriented = app.view();
    CHECK(std::abs(oriented.rotation - 22.5) < .001);
    CHECK(std::abs(oriented.tilt - 90.0 * 60 / r.height) < .001);
    CHECK(oriented.center == initial.center && oriented.metersPerPixel == initialScale);
    CHECK(app.render());
    f.touch(SDL_FINGERUP, .875f, .375f, 3);
    CHECK(app.view() == oriented);
    // Translate the remaining pair in two events. Their original separation is restored.
    f.touch(SDL_FINGERMOTION, .25f, .375f, 1);
    f.touch(SDL_FINGERMOTION, .5f, .375f, 2);
    const auto moved = app.view();
    CHECK(std::abs(moved.metersPerPixel - initialScale) < .001 && moved.center != oriented.center);
    CHECK(moved.rotation == oriented.rotation && moved.tilt == oriented.tilt);
    f.touch(SDL_FINGERUP, .5f, .375f, 2);
    f.touch(SDL_FINGERMOTION, .3f, .375f, 1);
    const auto panned = app.view();
    CHECK(panned.center != moved.center && panned.metersPerPixel == moved.metersPerPixel);

    SDL_Event lost{};
    lost.type = SDL_WINDOWEVENT;
    lost.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
    CHECK(app.handle(lost));
    f.touch(SDL_FINGERMOTION, .4f, .4f);
    f.touch(SDL_FINGERUP, .4f, .4f);
    CHECK(app.view() == panned);
    f.key(SDLK_r);
    CHECK(app.view() == initial);
}

void navigation(Fixture& f) {
    auto& app = f.app;
    const auto& state = app.state();
    const auto& area = app.layout();
    CHECK(state.page == Page::home && state.mode == Mode::day);
    CHECK(app.render());
    CHECK(!app.render() && app.timeout() == -1);
    f.key(SDLK_RETURN);
    CHECK(state.page == Page::home);
    f.key(SDLK_TAB);
    CHECK(app.controls().focus_visible() && app.controls().focused());
    CHECK(app.controls().focused()->readout() == "Chart");
    f.key(SDLK_RETURN);
    CHECK(state.page == Page::chart && area.chart == area.body);
    const auto initial = app.view();
    CHECK(initial.metersPerPixel == initialScale);
    zoomRange(f);
    chartGestures(f);
    // Age the initial press past Depot's long-press deadline without sleeping.
    f.mouse(SDL_MOUSEBUTTONDOWN, 220, 200, 600);
    app.render();
    CHECK(app.view() == initial && app.timeout() == -1);
    f.mouse(SDL_MOUSEMOTION, 260, 230);
    f.mouse(SDL_MOUSEBUTTONUP, 260, 230);
    CHECK(app.view().center != initial.center);
    f.key(SDLK_r);
    f.click(764, 355);
    CHECK(app.view().metersPerPixel == initialScale / 2);
    f.mouse(SDL_MOUSEBUTTONDOWN, 220, 200);
    f.mouse(SDL_MOUSEMOTION, 260, 230);
    f.mouse(SDL_MOUSEBUTTONUP, 260, 230);
    CHECK(app.view().center != initial.center);
    const auto afterDrag = app.view();
    const auto boat = state.boat;
    f.key(SDLK_ESCAPE);
    CHECK(state.page == Page::home);
    f.touch(SDL_FINGERDOWN, .5f, .4f);
    f.touch(SDL_FINGERUP, .5f, .4f);
    CHECK(state.page == Page::gauges && area.chart.width == 480 && area.instruments.width == 320);
    CHECK(app.render());
    f.touch(SDL_FINGERDOWN, .8f, .4f, 1, 600);
    app.render();
    f.touch(SDL_FINGERMOTION, .3f, .5f);
    f.touch(SDL_FINGERUP, .3f, .5f);
    CHECK(app.view() == afterDrag);
    f.touch(SDL_FINGERDOWN, .3f, .4f, 1, 600);
    app.render();
    f.touch(SDL_FINGERMOTION, .4f, .4f);
    f.touch(SDL_FINGERUP, .4f, .4f);
    const auto moved = app.view();
    CHECK(moved.center != afterDrag.center && moved.metersPerPixel == afterDrag.metersPerPixel);
    f.click(620, 22);
    CHECK(state.panel == Panel::modes);
    f.key(SDLK_SPACE);
    CHECK(state.panel == Panel::modes);
    f.key(SDLK_TAB);
    CHECK(app.controls().focused());
    f.key(SDLK_TAB);
    f.key(SDLK_RETURN);
    CHECK(state.mode == Mode::dusk && state.panel == Panel::none);
    f.key(SDLK_3);
    CHECK(state.page == Page::data && area.chart.width == 640 && area.instruments.width == 160);
    f.resize(360, 640);
    CHECK(area.instruments.y == area.chart.bottom());
    CHECK(state.boat == boat && app.view() == moved);
    f.touch(SDL_FINGERDOWN, .4f, .3f);
    f.touch(SDL_FINGERDOWN, .6f, .3f, 2);
    f.touch(SDL_FINGERMOTION, .8f, .3f, 2);
    f.touch(SDL_FINGERUP, .8f, .3f, 2);
    f.touch(SDL_FINGERUP, .4f, .3f);
    CHECK(app.view().metersPerPixel < moved.metersPerPixel);
    f.click(325, 80);
    CHECK(app.view() == initial);
    zoomRange(f);
    f.key(SDLK_RIGHT);
    CHECK(app.view().center != initial.center);
    f.key(SDLK_r);
    CHECK(app.view() == initial);
    f.key(SDLK_2);
    CHECK(area.instruments.y == area.chart.bottom());
    f.key(SDLK_HOME);
    f.click(180, 435);
    CHECK(state.panel == Panel::anchor);
    CHECK(app.render());
    f.key(SDLK_ESCAPE);
    f.click(60, 530);
    CHECK(state.panel == Panel::settings);
    f.key(SDLK_ESCAPE);
    f.click(150, 530);
    CHECK(state.panel == Panel::power);
    f.key(SDLK_ESCAPE);
    f.click(270, 530);
    CHECK(state.page == Page::radar);
    SDL_Event event{};
    event.type = SDL_WINDOWEVENT;
    event.window.event = SDL_WINDOWEVENT_MINIMIZED;
    CHECK(app.handle(event) && app.timeout() == -1 && !app.render());
    event.window.event = SDL_WINDOWEVENT_RESTORED;
    CHECK(app.handle(event) && app.render());
    f.key(SDLK_HOME);
    f.resize(1200, 720);
    f.click(40, 25);
    CHECK(state.page == Page::home);
    f.resize(800, 480);
    f.click(400, 355);
    CHECK(state.panel == Panel::modes);
    f.click(500, 207);
    CHECK(state.mode == Mode::night);
    for (auto mode : {Mode::day, Mode::dusk, Mode::night}) {
        f.key(SDLK_d);
        f.click(500, 87 + 58 * static_cast<int>(mode));
        for (int key : {SDLK_1, SDLK_2, SDLK_3}) {
            f.key(key);
            CHECK(state.mode == mode && app.view() == initial && state.boat == boat);
            CHECK(app.render());
        }
    }
}

void alarmLimits(SDL_Window* window) {
    using alarms::Limits;
    const auto pref = std::filesystem::temp_directory_path() /
                      ("helm-limits-" + std::to_string(alarms::Clock::now().time_since_epoch().count()));
    auto path = pref;
    path += ".alarms.json";
    {
        Fixture f{window, {window, pref}};
        f.tap("Settings");
        f.tap("Alarm limits");
        f.tap("CPA");
        f.tap("0");
        f.tap("Done");
        CHECK(f.app.state().panel == Panel::limitKeypad);
        f.tap("Delete");
        f.tap("1");
        f.tap("Done");
        f.tap("Cancel");
        CHECK(!std::filesystem::exists(path));
        f.tap("Alarm limits");
        f.tap("TCPA");
        f.tap("5");
        f.tap("Done");
        f.tap("Shallow depth");
        f.tap("9");
        f.tap(".");
        f.tap("5");
        f.tap("Done");
        for (auto [w, h] : {std::pair{800, 480}, std::pair{360, 640}}) {
            f.resize(w, h);
            auto capture = [&](std::string name) {
                if (!std::getenv("BBN_CAPTURE_LIMITS")) return;
                f.app.render();
                auto file = name + "-" + std::to_string(w) + ".bmp";
                CHECK(!SDL_SaveBMP(SDL_GetWindowSurface(window), file.c_str()));
            };
            capture("alarm-limits");
            f.tap("Immediate proximity");
            f.tap(".");
            f.tap("2");
            capture("alarm-keypad");
            f.tap("Back");
        }
        f.tap("Save");
        f.app.monitor();
        CHECK(f.app.topAlarm() && f.app.topAlarm()->event.key.condition == alarms::Condition::depth);
        const auto saved = Limits::load(path).value();
        CHECK(saved.values[Limits::depth] == 9.5 && saved.values[Limits::tcpa] == 5 &&
              saved.values[Limits::cpa] == .5 && saved.values[Limits::close] == .1);
        f.tap("Alarm limits");
        f.tap("Defaults");
        f.tap("Cancel");
        f.app.monitor();
        CHECK(f.app.topAlarm());
    }
    {
        const std::string_view args[]{"--tcpa-minutes=15"};
        Fixture f{window, {window, pref, parseLaunch(args)}};
        f.app.monitor();
        CHECK(f.app.topAlarm() && f.app.topAlarm()->event.key.condition == alarms::Condition::depth);
        f.tap("Settings");
        f.tap("Alarm limits");
        f.tap("TCPA");
        CHECK(f.app.state().panel == Panel::limits);
        f.tap("Shallow depth");
        f.tap("Off");
        f.tap("Save");
        f.app.monitor();
        CHECK(!f.app.topAlarm() && Limits::load(path)->values[Limits::tcpa] == 5);
        f.resize(800, 480);
    }
    {
        Fixture f{window, {window, pref}};
        f.tap("Settings");
        f.tap("Alarm limits");
        f.tap("Defaults");
        f.tap("Save");
        CHECK(Limits::load(path)->values == Limits{}.values);
        std::filesystem::remove(path);
        std::filesystem::create_directory(path);
        f.tap("Alarm limits");
        f.tap("Save");
        CHECK(f.app.state().panel == Panel::limits);
        std::filesystem::remove(path);
    }
    std::ofstream(path) << "broken";
    Fixture f{window, {window, pref}};
    CHECK(f.app.topAlarm() && f.app.topAlarm()->event.key.condition == alarms::Condition::storage);
    f.tap("Settings");
    f.tap("Alarm limits");
    f.tap("Save");
    CHECK(!f.app.topAlarm());
    std::filesystem::remove(path);
}

void demos(Fixture& f) {
    const auto& state = f.app.state();
    CHECK(state.mode == Mode::night && state.page == Page::home);
    f.click(120, 360);
    CHECK(state.panel == Panel::pilot && state.heading == state.boat.cog);
    CHECK(f.app.render());
    f.click(540, 254);
    CHECK(state.heading == 43 && state.boat.cog == 38);
    f.key(SDLK_ESCAPE);
    f.click(260, 360);
    CHECK(state.panel == Panel::anchor && state.radius == 50);
    CHECK(f.app.render());
    f.key(SDLK_KP_ENTER);
    CHECK(state.radius == 50);
    f.click(540, 254);
    CHECK(state.radius == 55);
    f.key(SDLK_SPACE); // The pointer left no visible keyboard focus.
    CHECK(state.radius == 55);
    f.click(400, 324);
    f.click(540, 360);
    CHECK(state.panel == Panel::settings && state.soundings);
    CHECK(f.app.render());
    f.click(400, 254);
    CHECK(!state.soundings);
    f.key(SDLK_ESCAPE);
    f.click(680, 360);
    CHECK(state.panel == Panel::power);
    CHECK(f.app.render());
    f.click(300, 324);
    CHECK(state.panel == Panel::none);
    f.click(680, 360);
    f.click(500, 324);
    CHECK(state.panel == Panel::sleeping);
    CHECK(f.app.render());
    f.click(400, 324);
    CHECK(state.panel == Panel::none);
    f.key(SDLK_1);
    const auto before = f.app.view();
    f.click(743, 24);
    CHECK(state.panel == Panel::mob && state.mark == state.boat.position);
    CHECK(f.app.render());
    f.key(SDLK_RETURN);
    CHECK(state.panel == Panel::mob);
    f.mouse(SDL_MOUSEBUTTONDOWN, 75, 170);
    f.mouse(SDL_MOUSEMOTION, 225, 230);
    f.mouse(SDL_MOUSEBUTTONUP, 225, 230);
    f.key(SDLK_PLUS);
    f.key(SDLK_e);
    f.key(SDLK_w);
    CHECK(f.app.view() == before);
    f.key(SDLK_AC_BACK);
    CHECK(state.mark && state.panel == Panel::none);
    f.key(SDLK_m);
    f.click(500, 324);
    CHECK(state.panel == Panel::clearMob);
    CHECK(f.app.render());
    f.key(SDLK_TAB); // Keep mark is the first keyboard choice.
    f.key(SDLK_RETURN, true);
    CHECK(state.mark && state.panel == Panel::clearMob);
    f.key(SDLK_SPACE);
    CHECK(state.mark && state.panel == Panel::mob);
    f.click(500, 324);
    f.key(SDLK_ESCAPE);
    CHECK(state.mark && state.panel == Panel::mob);
    f.click(500, 324);
    f.click(500, 324);
    CHECK(state.mark && state.panel == Panel::mob);
    f.click(500, 324);
    f.click(300, 324);
    CHECK(!state.mark && state.panel == Panel::none);
    f.key(SDLK_m);
    f.key(SDLK_TAB);
    f.key(SDLK_TAB);
    f.key(SDLK_RETURN);
    CHECK(state.mark && state.panel == Panel::clearMob);
    f.key(SDLK_TAB);
    f.key(SDLK_TAB);
    f.key(SDLK_KP_ENTER);
    CHECK(!state.mark && state.panel == Panel::none);
}
void gps(Fixture& f) {
    const auto& state = f.app.state();
    f.app.receive({gpsd::Status::noFix});
    f.key(SDLK_m);
    CHECK(!state.mark && !state.position());
    f.key(SDLK_ESCAPE);
    f.key(SDLK_2);
    auto initial = f.app.view();
    gpsd::Report report{gpsd::Status::valid};
    report.expires = gpsd::Clock::now() + gpsd::lifetime;
    report.fix.position = chart_api::chart::GeoPosition{42, -71};
    report.fix.fix = chart_api::chart::FixQuality::standard;
    report.fix.speedOverGroundKnots = 14;
    f.app.receive(report);
    f.app.render();
    CHECK(state.position() == report.fix.position && state.speed() == 14 && !state.course());
    CHECK(f.app.view() != initial);
    f.key(SDLK_m);
    auto first = state.mark;
    CHECK(first == report.fix.position);
    f.key(SDLK_ESCAPE);
    f.key(SDLK_LEFT);
    auto panned = f.app.view();
    report.fix.position->longitude += 1;
    f.app.receive(report);
    CHECK(f.app.view() == panned && state.position() != first);
    f.key(SDLK_e);
    f.key(SDLK_w);
    f.key(SDLK_r);
    CHECK(f.app.view() != panned);
    CHECK(f.app.view().rotation == 0 && f.app.view().tilt == 0);
    f.key(SDLK_m);
    CHECK(state.mark == first);
    f.key(SDLK_ESCAPE);
    report.expires = gpsd::Clock::now();
    f.app.receive(report);
    CHECK(!state.position() && !state.speed() && state.gps->status == gpsd::Status::stale);
    CHECK(state.mark == first);
}
void connectionSettings(SDL_Window* window) {
    ConnectionEditor navigation;
    navigation.page = ConnectionEditor::Page::check;
    navigation.index = 2;
    navigation.visit(ConnectionEditor::Page::form);
    navigation.index = 3;
    CHECK(navigation.back() && navigation.index == 2);
    constexpr auto path = "test-mode.connections.json";
    std::filesystem::remove(path);
    for (auto mode : modeNames) {
        std::ofstream("test-mode") << mode;
        Fixture f{window};
        auto& state = f.app.state();
        f.resize(800,480);
        f.click(540,360);
        CHECK(state.panel == Panel::settings);
        f.click(400,202);
        CHECK(state.panel == Panel::connections);
        auto capture = [&](std::string shape) {
            f.app.render();
            if(std::getenv("BBN_CAPTURE_CONNECTIONS")) {
                auto name = "connections-"+shape+"-"+mode+".bmp";
                CHECK(SDL_SaveBMP(SDL_GetWindowSurface(window), name.c_str())==0);
            }
        };
        capture("wide");
        for (auto title : {"GNSS", "Depth sounder", "Speed transducer", "Wind transducer",
                           "Heading / AHRS / INS", "AIS receiver", "Autopilot"}) {
            auto row = f.find(title);
            CHECK(row && row->bounds().height >= 48 && row->bounds().bottom() <= 480);
        }
        for (auto title : {"GPS position", "Speed over ground", "Course over ground", "Wind angle",
                           "Apparent wind", "True heading", "Magnetic heading", "Pitch", "Roll"})
            CHECK(!f.find(title));
        f.tap("Autopilot");
        CHECK(state.panel == Panel::pilot);
        f.tap("Close");
        f.click(540,360);
        f.tap("Boat data");
        f.touch(SDL_FINGERDOWN, .5f,.65f);
        f.touch(SDL_FINGERMOTION,.5f,.25f);
        f.touch(SDL_FINGERUP,.5f,.25f);
        CHECK(f.find("Connections"));
        f.resize(360,640);
        capture("portrait");
        f.tap("Wind transducer");
        f.tap("Check receiver");
        f.tap("GPS service");
        f.tap("Back");
        f.tap("Back");
        CHECK(f.find("Automatic") && !f.find("GPS service"));
        f.tap("+ Add device");
        CHECK(!f.find("GPS service"));
        f.tap("Cancel");
        f.tap("Cancel");
        f.tap("Connections");
        f.tap("GPS service");
        CHECK(f.find("View details"));
        f.tap("View details");
        f.key(SDLK_ESCAPE);
        f.tap("Back");
        CHECK(f.app.controls().focused());
        f.key(SDLK_ESCAPE);
        CHECK(f.find("Connections"));
        CHECK(!std::filesystem::exists(path));
        f.resize(800,480);
        f.tap("+ Add device");
        capture("add");
        auto inputFor = [&](std::string_view title) {
            auto field = dynamic_cast<const uwd::Container*>(f.find(title));
            CHECK(field && !field->children().empty());
            auto* input = dynamic_cast<const uwd::TextInput*>(field->children().front().get());
            CHECK(input);
            return input;
        };
        auto receiverName = [&] { return std::string(inputFor("Device name")->text()); };
        auto replace = [&](const uwd::TextInput* input, const char* value) {
            auto b = input->bounds();
            f.click(int(b.right() - 20), int(b.y + b.height / 2));
            CHECK(f.app.controls().focused() == input);
            SDL_Event select{};
            select.type = SDL_KEYDOWN;
            select.key.keysym.sym = SDLK_a;
            select.key.keysym.mod = KMOD_CTRL;
            CHECK(f.app.handle(select));
            SDL_Event text{};
            text.type = SDL_TEXTINPUT;
            SDL_strlcpy(text.text.text, value, sizeof text.text.text);
            CHECK(f.app.handle(text));
            f.key(SDLK_ESCAPE);
            CHECK(input->text() == value);
        };
        f.tap("GPS service");
        f.tap("✓ Discover automatically");
        auto* gps = dynamic_cast<const uwd::HostInput*>(inputFor("Host"));
        CHECK(gps && inputFor("Port")->text() == "2947");
        replace(gps, "off");
        f.tap("Validate");
        CHECK(f.app.controls().focused() == gps);
        f.key(SDLK_ESCAPE);
        replace(gps, "[::1]");
        f.tap("Save for later");
        CHECK(f.find("Save"));
        f.tap("Cancel");
        f.tap("Cancel");
        f.tap("Signal K server");
        auto* url = inputFor("Discovery URL");
        replace(url, "http://deck.local:0");
        f.tap("Validate");
        CHECK(f.app.controls().focused() == url);
        f.key(SDLK_ESCAPE);
        replace(url, "http://[::1]:3000/signalk");
        f.tap("Save for later");
        CHECK(f.find("Save"));
        f.tap("Cancel");
        f.tap("Cancel");
        f.tap("USB or serial cable");
        CHECK(receiverName() == "GNSS" && f.find("Auto"));
        f.tap("Baud rate");
        f.tap("4800");
        CHECK(f.find("4800"));
        f.tap("Data format");
        f.tap("NMEA 0183");
        CHECK(receiverName() == "NMEA 0183" && f.find("4800"));
        f.tap("Baud rate");
        f.tap("Auto");
        CHECK(f.find("Auto"));
        f.tap("Validate");
        CHECK(f.app.controls().text_request());
        SDL_Event entry{};
        entry.type = SDL_TEXTINPUT;
#ifdef _WIN32
        SDL_strlcpy(entry.text.text, "COM7", sizeof entry.text.text);
        CHECK(f.app.handle(entry));
#else
        SDL_strlcpy(entry.text.text, "/dev/serial/by-id/", sizeof entry.text.text);
        CHECK(f.app.handle(entry));
        SDL_strlcpy(entry.text.text, "usb-Helm_GNSS_321-if00", sizeof entry.text.text);
        CHECK(f.app.handle(entry));
#endif
        f.key(SDLK_ESCAPE);
#ifdef _WIN32
        CHECK(receiverName().ends_with("COM7"));
#else
        CHECK(receiverName().ends_with("Helm GNSS 321"));
#endif
        capture("serial");
        f.tap("Save for later");
        f.tap("Cancel");
        f.tap("Cancel");
        f.tap("Boat network");
        f.tap("Connect to TCP host");
        auto* host = dynamic_cast<const uwd::HostInput*>(inputFor("TCP host"));
        auto* port = dynamic_cast<const uwd::PortInput*>(inputFor("Port"));
        CHECK(host && port);
        replace(host, "bad..name");
        f.tap("Validate");
        CHECK(f.app.controls().focused() == host);
        f.key(SDLK_ESCAPE);
        replace(host, "deck.local");
        CHECK(receiverName().ends_with("deck.local"));
        replace(port, "65536");
        f.tap("Validate");
        CHECK(f.app.controls().focused() == port);
        f.key(SDLK_ESCAPE);
        replace(port, "65535");
        f.tap("Save for later");
        CHECK(f.find("Save"));
        f.tap("Cancel");
        f.tap("Cancel");
        f.tap("Listen on UDP");
        auto* address = dynamic_cast<const uwd::IPv4Input*>(inputFor("UDP listen address"));
        CHECK(address && address->text() == "0.0.0.0");
        replace(address, "deck.local");
        f.tap("Validate");
        CHECK(f.app.controls().focused() == address);
        f.key(SDLK_ESCAPE);
        replace(address, "127.0.0.1");
        CHECK(receiverName().ends_with("UDP 10110"));
        f.tap("Save for later");
        f.tap("Cancel");
        CHECK(!std::filesystem::exists(path));
        replace(inputFor("Device name"), "Cabin AIS");
        f.tap("Data format");
        f.tap("AIS only");
        CHECK(receiverName() == "Cabin AIS");
        capture("network");
        f.tap("Save for later");
        f.tap("Save");
        auto p = vessel::Preferences::load(path);
        CHECK(p && p->inputs.size() == 1 && !p->inputs[0].enabled);
        CHECK(p->inputs[0].input.address == "127.0.0.1" && p->inputs[0].input.portOrBaud == 10110);
        CHECK(p->inputs[0].name == "Cabin AIS" && p->inputs[0].input.id == 11);
        CHECK(p->inputs[0].input.transport == vessel::Transport::udp &&
              p->inputs[0].input.protocol == vessel::Protocol::ais);
        f.tap("Cabin AIS");
        f.tap("Menu");
        f.tap("Enable");
        f.tap("Save");
        CHECK(vessel::Preferences::load(path)->inputs[0].enabled);
        f.tap("Menu");
        f.tap("Advanced");
        f.click(765, 134);
        f.click(765, 238);
        f.tap("Review changes");
        f.tap("Save");
        p = vessel::Preferences::load(path);
        CHECK(p && p->inputs[0].input.priority == 10 && p->recoveryMs == 500);
        f.tap("Menu");
        f.tap("Disable");
        f.tap("Save");
        CHECK(!vessel::Preferences::load(path)->inputs[0].enabled);
        f.tap("Menu");
        f.tap("Remove");
        f.tap("Cancel");
        CHECK(vessel::Preferences::load(path)->inputs.size() == 1);
        f.tap("Remove");
        f.tap("Confirm removal");
        CHECK(vessel::Preferences::load(path)->inputs.empty());
        f.tap("Back");
        f.tap("Back");
        CHECK(state.panel == Panel::settings);
        f.key(SDLK_ESCAPE);
        f.key(SDLK_HOME);
        vessel::Preferences full;
        for (uint8_t id = 11; id < 27; ++id)
            full.inputs.push_back({{id, vessel::Protocol::ais, vessel::Transport::udp, "0.0.0.0", 10100 + id},
                                   false,
                                   std::string(80, 'A')});
        CHECK(full.save(path));
        Fixture many{window};
        many.click(540, 360);
        many.tap("Boat data");
        many.resize(360, 640);
        many.tap("Connections");
        for (int j = 0; j < 19; ++j)
            many.key(SDLK_TAB);
        many.app.render();
        auto focused = many.app.controls().focused();
        CHECK(focused && focused->bounds().bottom() <= 640);
        many.key(SDLK_ESCAPE);
        many.tap("Home");
        CHECK(many.app.state().panel == Panel::none);
        many.resize(800, 480);
        std::filesystem::remove(path);
    }
}
} // namespace

int main(int argc, char** argv) try {
    // Exercise SDL queueing without opening the host sound server or playing a real MOB alert.
    CHECK(SDL_setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
    unsigned flags = SDL_WINDOW_RESIZABLE;
#ifndef CHART_API_CHART_CAMERA_ONLY
    const bool captureAnchor = argc == 3 && std::string_view(argv[1]) == "--anchor-watch";
    bool capture = argc == 3 && (std::string_view(argv[1]) == "--chart-tools" ||
                                std::string_view(argv[1]) == "--traffic");
#ifdef HELM_GUIDANCE_FIXTURES
    capture |= argc == 3 && std::string_view(argv[1]) == "--guidance";
#endif
    const bool setupWatch = argc == 2 && std::string_view(argv[1]) == "--anchor-setup";
    const bool scannerSetup = argc == 3 && std::string_view(argv[1]) == "--setup-scanners";
    if (capture || captureAnchor || setupWatch || scannerSetup) {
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
        SDL_CreateWindow("Test", 0, 0, 800, 480, flags), SDL_DestroyWindow);
    CHECK(window);
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (flags & SDL_WINDOW_VULKAN) {
        if (scannerSetup) {
            setupScanners(window.get(), argv[2]);
            return 0;
        }
        if (setupWatch) {
            auto dir = std::filesystem::temp_directory_path() /
                       ("helm-setup-" + std::to_string(anchor::Clock::now().time_since_epoch().count()));
            anchorWatch(window.get(), dir, false);
            std::filesystem::remove_all(dir);
            return 0;
        }
        if (std::string_view(argv[1]) == "--traffic") {
            trafficCapture(window.get(), argv[2]);
            return 0;
        }
#ifdef HELM_GUIDANCE_FIXTURES
        if (std::string_view(argv[1]) == "--guidance") {
            guidance(window.get(), argv[2]);
            return 0;
        }
#endif
        if (captureAnchor) {
            anchorWatch(window.get(), argv[2], true);
            return 0;
        }
        anchorWatch(window.get(), std::filesystem::path(argv[2]) / "watch", false);
        storageFailures(window.get(), std::filesystem::path(argv[2]) / "storage");
        radarReset(window.get(), std::filesystem::path(argv[2]) / "radar");
        helmSafety(window.get(), std::filesystem::path(argv[2]) / "typing");
        chartTools(window.get(), argv[2]);
        return 0;
    }
#endif
    if (argc == 2 && std::string_view(argv[1]) == "--alarm-limits") {
        alarmLimits(window.get());
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--instruments") {
        instrumentLayouts(window.get());
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--boat-data-locale") {
        Fixture f{window.get(), {window.get(), "locale-mode"}};
        f.click(540, 360);
        f.tap("Bootsdaten");
        f.resize(360, 640);
        CHECK(f.find("Echolot") && f.find("Windgeber") && f.find("Kurs / AHRS / INS"));
        f.tap("+ Neu");
        f.tap("Bordnetz");
        f.tap("UDP-Empfang");
        CHECK(f.find("UDP-Empfangsadresse"));
        CHECK(f.find("Gerätename"));
        f.tap("Abbrechen");
        f.tap("Abbrechen");
        f.tap("Abbrechen");
        f.tap("Verbindungen");
        f.tap("Back");
        f.tap("MOB");
        CHECK(f.app.state().panel == Panel::mob);
        return 0;
    }
    if (argc == 4 && std::string_view(argv[1]) == "--boat-data") {
        boatData(window.get(), std::stoi(argv[2]), std::stoi(argv[3]));
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--sensors") {
        liveInstruments(window.get(), std::stoi(argv[2]));
        return 0;
    }
    antennaPlacement();
    receiverSettings(window.get());
    chartStorage();
    {
        Fixture f{window.get()};
        f.key(SDLK_m);
        f.app.monitor();
        auto mark = f.app.state().mark;
        CHECK(mark);
        f.tap("Alarms");
        CHECK(f.app.state().panel == Panel::alarms);
        f.tap("Silence all");
        f.tap("Acknowledge");
        CHECK(f.app.state().mark == mark);
        f.tap("Close");
        f.key(SDLK_F8);
        CHECK(f.app.state().panel == Panel::alarms);
        f.resize(360, 640);
        f.tap("History / List");
        f.tap("Close");
        f.resize(800, 480);
    }
    startupOptions(window.get());
    noRadar(window.get());
    hardwareOptions(window.get());
#ifndef CHART_API_CHART_CAMERA_ONLY
    cachedStartup(window.get());
#endif
    voyage(window.get());
    std::filesystem::remove("test-voyage.jsonl");
    connectionSettings(window.get());
    std::ofstream("test-mode") << "invalid";
    {
        Fixture f{window.get()};
        navigation(f);
    }
    {
        Fixture f{window.get()};
        demos(f);
    }
    {
        Fixture f{window.get()};
        gps(f);
    }
    std::filesystem::remove("test-mode");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
