/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once

#include <chart_api/chart/engine.hpp>
#include "app/launch.hpp"
#include "pilot/control.hpp"
#include "alarms/audio.hpp"
#include "alarms/service.hpp"
#include <map>
#include <set>
#include "radar/display.hpp"
#include "chart/vessel.hpp"
#include "chart/traffic.hpp"
#include "ui/connections/editor.hpp"
#include "ui/instruments/layout.hpp"
#include <functional>
#include <uwd/wind_instrument.hpp>
#ifndef CHART_API_CHART_CAMERA_ONLY
#include "anchor/watch.hpp"
#include <uwd/vulkan_renderer.hpp>
#endif
#include <uwd/sdl2_input.hpp>

#include <filesystem>
#include <optional>
#include <vector>
#include <unordered_map>

namespace helm {
namespace chart = chart_api::chart;

enum class MobWarning { none, unsaved, removalFailed };
enum class Mode { day, dusk, night };
inline constexpr const char* modeNames[]{"Day", "Dusk", "Night"};
enum class Panel { none, forecast, objects, guidance, nextLeg, stopRoute, modes, pilot, anchor, settings, instruments, connections, playback, traffic, power, sleeping, mob, clearMob, alarms, disarm, confirmSetup, limits, limitKeypad };

struct Instruments {
    chart::GeoPosition position{};
    double sog{};
    int cog{};
    bool operator==(const Instruments&) const = default;
};

struct State {
    Equipment equipment;
    Page page = Page::home;
    Mode mode = Mode::day;
    Panel panel = Panel::none;
    MobWarning mobWarning{};
    Instruments boat; // Demo data only.
    std::optional<gpsd::Report> gps;
    std::shared_ptr<const vessel::Snapshot> readings;
    std::optional<double> depth() const {
        return readings ? readings->depth() : std::nullopt;
    }
    std::optional<double> wind(vessel::Q q) const {
        if (!equipment.windSensor) return {};
        return readings ? readings->value(q) : std::nullopt;
    }
    std::optional<chart::GeoPosition> position() const {
        return gps ? gps->fix.position : std::optional{boat.position};
    }
    std::optional<double> speed() const {
        return gps ? gps->fix.speedOverGroundKnots : std::optional{boat.sog};
    }
    std::optional<double> course() const {
        return gps ? gps->fix.courseOverGroundTrue : std::optional<double>{boat.cog};
    }
    std::optional<chart::GeoPosition> mark;
    int radius = 50, heading = boat.cog;
    bool soundings = true, mobActive{}, replay{};
};

struct Layout {
    uwd::Rect body, chart, instruments, modeButton, mobButton;
    bool compact = false, portrait = false;
    float scale = 1;
};

inline constexpr double initialScale = 20; // Projected metres per logical pixel.

class Helm {
  public:
    Helm(SDL_Window* window, std::filesystem::path preference, chart::StorageOptions storage = {});
    Helm(SDL_Window* window, std::filesystem::path preference, const Launch& launch);
    bool settingsRequested() const { return settings; }
    bool prepareToClose();
    ~Helm();
    void startGps(std::string endpoint, std::string device = {});
    void receive(gpsd::Report report);
    bool handle(const SDL_Event& event); // False requests application exit.
    void monitor(alarms::Clock::time_point now = alarms::Clock::now());
    bool render();
    void snapshot(const std::filesystem::path&);
    int timeout() const;

    const State& state() const { return model; }
    const alarms::Service& events() const { return alarmService; }
    const alarms::Entry* topAlarm() const { return alarmService.first(); }
    const Layout& layout() const { return area; }
    chart::Vessel vesselGeometry() const { return engine->navigation().snapshot().vessel; }
    chart::View view() const { return engine->actions().view(); }
#ifndef CHART_API_CHART_CAMERA_ONLY
    bool runSetup(const Launch&);
    const anchor::Watch& anchorWatch() const { return watch; }
    bool nightShadowVisible() const {
        return vulkan && !area.chart.empty() && engine->layers().status(chart::Layer::nightShadow).effective;
    }
    chart::RadarStatus radarStatus() const {
        return scope ? engine->radar().status(scope->registeredId) : chart::RadarStatus{};
    }
#endif
    const uwd::Ui& controls() const { return ui; }

  private:
    SDL_Window* window;
    std::filesystem::path preference;
    State model;
    Layout area;
    std::unique_ptr<chart::Engine> engine;
    chart::View initial;
    uwd::Ui ui;
    uwd::Sdl2Input input{ui};
    std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> frame{nullptr, SDL_FreeSurface};

    vessel::Service vesselData;
    vessel::Preferences sensors;
    std::filesystem::path sensorFile, recording;
    unsigned recordingPart{};
    std::string gpsEndpoint, gpsDevice;
    ConnectionEditor editor;
    ReceiverEvents receiverEvents;
    void addOverview();
    void addSources();
    ConnectionEditor::Receivers antennaSources() const;
    void addAntennas();
    void applyAntenna(const vessel::GnssReceiver&);
    vessel::Antenna activeAntenna;
    bool dimensionsInFeet{};

    void saveConnections();
    void reviewConnections();
    void connectionBack();
    bool configError{}, liveSession{};
    void addConnections();
    pilot::Controller steering;
    bool pilotChanged{}, hadHeading{};
    bool pilotHeading() const;
    void addPilot();
    void connect(const vessel::Preferences&);
    vessel::Subscription readings;
    dashboard::Layout instrumentLayout;
    dashboard::Editor instrumentEditor;
    std::filesystem::path instrumentFile;
    bool layoutError{};
    std::vector<std::function<void()>> instrumentUpdates;
    void addInstrumentEditor();
    void updateInstruments();
    bool follow = true, awaitingFirstFix = false;
    gpsd::Clock::time_point clockRefresh{};
    bool needsClock() const;
    static void wakeForData();
    void refreshGps();
    TrafficLayer trafficLayer;
    traffic::Filter trafficFilter{};
    traffic::Order trafficOrder{};
    std::vector<traffic::Identity> overlap;
    size_t trafficOffset{};
    bool trafficChanged{}, trafficDetails{}, trafficMore{};
    vessel::Clock::time_point nextTraffic{};
    void monitorTraffic();
    void addTraffic();
    void openTraffic();
    void refreshRadar();
    void showTraffic(const vessel::TrafficUpdate&);
    void inspectTraffic(uwd::Point);
    void centerOnFix();
    bool hidden{}, settings{}, canSetup{};
    std::optional<radar::Display> scope;
    bool vulkan{};
#ifndef CHART_API_CHART_CAMERA_ONLY
    anchor::Watch watch;
    std::optional<anchor::GeoPoint> anchorSelection;
    std::optional<chart::GroupId> anchorGroup;
    bool choosingAnchor{}, anchorChanged{}, circleFailed{};
    std::optional<anchor::Fix> anchorFix() const;
    void addAnchor();
    void addAnchorChart();
    void drawGuard();
    void locateGuard();
    void monitorAnchor(alarms::Clock::time_point now);
    void requestSetup();
    std::unique_ptr<uwd::VulkanRenderer> widgets;
    VkRenderPass pass{};
    std::exception_ptr drawError;
    void attach();
    struct Tools;
    std::unique_ptr<Tools> tools;
    void requestMob();
    void launchRoutes();
    void addGuidanceButton();
    void addGuidance();
    void refreshGuidance();
    friend struct GuidanceFixture;
    friend struct SetupFixture;
    void updateTools();
    void refreshMarkStorage();
    bool toolInput(SDL_Event);
    void inspectObjects(uwd::Point, bool always);
    void addObjects();
    bool objectsChanged{};
    void pollObjects();
    void objectDetails();
    friend struct ObjectFixture;
    bool chartBusy() const;
    void addForecast();
    void openForecast();
    void pollForecast();
#endif
    void addRadar();
    void rebuild();
    alarms::Audio sound;
    alarms::Service alarmService{std::ref(sound)};
    alarms::Depth depthAlarm;
    alarms::LimitEditor limitEditor;
    void applyLimits();
    void addLimits();
    double shallowMetres{};
    struct Scanner {
        std::unique_ptr<radar::AlarmStream> stream;
        std::unique_ptr<radar::TargetStream> targets;
        radar::RadarTime nextPoll{};
        std::map<std::string, int64_t> stamps;
        std::set<std::string> active;
        bool overflow{};
    };
    std::map<std::string, Scanner> scanners;
    void monitorScanners();
    size_t alarmIndex{};
    bool alarmHistory{};
    std::optional<alarms::Entry> alarmShown;
    void addAlarms();
    void addHeader();
    void addHome();
    void addChart();
    void addInstruments(std::span<const vessel::Q> slots);
    void addPanel();
    void show(Page page);
    void open(Panel panel);
    void select(Mode mode);
    void reset();
    struct Finger {
        SDL_FingerID id;
        uwd::Point position;
    };
    struct ChartGesture {
        SDL_TouchID device{};
        std::vector<Finger> fingers;
        Uint8 button{};
        uwd::Point mouse{};
        std::optional<uwd::Point> start;
    } gesture;
    void chartInput(const SDL_Event& event);
    void chartTouch(const SDL_TouchFingerEvent& event);
    void orientDrag(uwd::Point motion);
    void orient(double rotation, double tilt);
    void zoom(double factor, uwd::Point anchor);
    void pan(uwd::Point delta);
    bool shortcut(SDL_Keycode key);
};

inline uwd::Point middle(uwd::Rect r) {
    return {r.x + r.width / 2, r.y + r.height / 2};
}
} // namespace helm
