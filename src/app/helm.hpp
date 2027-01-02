/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once

#include <chart_api/chart/engine.hpp>
#include "app/launch.hpp"
#include "app/preferences.hpp"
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
#include "chart/status.hpp"
#include <functional>
#ifndef CHART_API_CHART_CAMERA_ONLY
#include "anchor/watch.hpp"
#include "chart/objects.hpp"
#include <uwd/vulkan_renderer.hpp>
#endif
#include <uwd/sdl2_input.hpp>

#include <filesystem>
#include <optional>
#include <vector>
#include <unordered_map>

namespace uwd {
class Button;
class ScrollView;
}
namespace helm {
namespace chart = chart_api::chart;
struct Check;
struct Notice;
enum class Level;

enum class MobWarning { none, unsaved, removalFailed };
enum class Mode { day, dusk, night };
inline constexpr const char* modeNames[]{"Day", "Dusk", "Night"};
enum class Panel { none, status, forecast, search, here, details, guidance, nextLeg, stopRoute, modes, pilot, anchor, settings, instruments, connections, playback, traffic, power, sleeping, mob, clearMob, alarms, disarm, confirmSetup, limits, keypad, about };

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
    const charts::Status& chartStatus() const { return chartWatch.status(); }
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
    void tapChart(uwd::Point);
    void dropLine();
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
    friend struct ObjectFixture;
    bool chartBusy() const;

    // What a touch on the chart found. See ui/query.cpp.
    struct Query {
        enum class Shown { nothing, line, card };
        bool active{}, raster{}, charted{}, failed{};
        bool menu{}; // What's here, which ends with its sheet.
        Shown shown{};
        uwd::Point at{};
        chart::GeoPosition position;
        std::vector<traffic::Identity> contacts; // They come before the objects.
        std::optional<chart::QueryTask<std::vector<charts::Seen>>> reading;
        std::vector<charts::Seen> seen;
        charts::Place place;
        size_t index{};
        gpsd::Clock::time_point asked{}, until{};
        size_t size() const { return contacts.size() + place.objects.size(); }
    } query;
    struct QueryView {
        uwd::Widget *line{}, *card{}, *close{}, *notice{};
        uwd::Button *details{}, *next{};
        uwd::Rect noticeHome;
    } queryView;
    std::optional<chart::GroupId> queryGroup;
    uwd::ScrollView* hereList{};
    static constexpr auto holdTime = std::chrono::milliseconds(600);
    bool canQuery() const;
    void queryChart(uwd::Point);
    void readObjects(std::vector<chart::FeatureId>, std::vector<chart::PickedPoint>);
    void answerQuery();
    void pollQuery();
    void pollHold();
    std::optional<gpsd::Clock::time_point> queryDeadline() const;
    void closeQuery();
    const charts::Sighting* shownObject() const;
    void markQuery();
    std::string fromBoat(chart::GeoPosition) const;
    std::pair<charts::Sighting, Level> trafficSighting(const traffic::Identity&) const;
    void addQuery();
    uwd::Rect queryBounds() const;
    void placeQuery();
    void openDetails();
    void addDetails();
    void openHere(uwd::Point);
    void leaveHere(std::function<void(chart::GeoPosition)>);
    void addHere();
    void listObjects();
    void showObject(size_t index);

    // Search by name or type. See ui/search.cpp.
    uwd::ScrollView* foundList{};
    uwd::Button* foundButton{};
    void search();
    void pollSearch();
    void listFound();
    void locate(chart::FeatureId, chart::GeoPosition);
    void addSearch();
    void addForecast();
    void openForecast();
    void pollForecast();
#endif
    void addRadar();
    void rebuild();
    alarms::Audio sound;
    alarms::Service alarmService{[this](bool play) {
        const bool worked = sound(play);
        if (play) played = Tone{alarms::Clock::now(), worked};
        return worked;
    }};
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
        radar::Monitoring status{};
    };
    std::map<std::string, Scanner> scanners;
    void monitorScanners();
    size_t alarmIndex{};
    bool alarmHistory{};
    std::optional<alarms::Entry> alarmShown;
    void addAlarms();

    // What the chart and the sensors are really doing. See ui/status.cpp.
    charts::Watch chartWatch;
    std::vector<chart::Subscription> chartEvents;
    bool chartsChanged = true;
    chart::View chartView{};
    gpsd::Clock::time_point nextChartPoll{}, nextAge{};
    // A receiver sends at least one fix per second. Longer silence gets a warning.
    static constexpr auto fixQuiet = std::chrono::seconds(2);
    std::optional<gpsd::Clock::time_point> lastFix; // When it was received.
    friend struct TestAccess;
    void watchCharts();
    bool refreshCharts(); // Returns whether the strip has something new to say.
    bool aging(gpsd::Clock::time_point now) const;
    Notice chartNotice() const;
    Notice scaleNotice() const;
    Notice depthNotice() const;
    Notice gpsNotice() const;
    void addStatusStrip();
    void addChartNotice();
    std::optional<uwd::Rect> anchorBounds() const, guidanceBounds() const; // Of their buttons, if shown.

    // The Status page. See ui/checks.cpp.
    uwd::ScrollView* pageList{};
    Panel listPanel{};
    std::map<Panel, float> scrolled; // Where a page was left.
    std::vector<std::function<void()>> checkUpdates;
    struct Tone {
        alarms::Clock::time_point at;
        bool worked{};
    };
    std::optional<Tone> played;
    std::string recordingProblem;
    gpsd::Clock::time_point recordingAsked{};
    static bool fullPage(Panel);
    std::string chartTaskOpen() const;
    Check sensorCheck(vessel::Device) const;
    Check radarCheck() const;
    Check pilotCheck() const;
    Check chartCheck() const;
    Check forecastCheck() const;
    Check recordingCheck() const;
    Check storageCheck() const;
    Check soundCheck() const;
    void toggleRecording();
    enum class ChartTask { installed, updates, import };
    void manageCharts(ChartTask = ChartTask::installed);
    void addStatusPage();

    // A panel opened with visit() goes back to where it came from.
    struct Place {
        Page page;
        Panel panel;
    };
    std::vector<Place> trail;
    std::optional<std::vector<Place>> packsTrail; // Of the chart manager.
    std::vector<Place> trailFromHere() const;
    void visit(Panel);
    void leave(Panel otherwise = Panel::none);
    void openDevice(vessel::Device);

    // One number, typed on large keys, in the unit that the interface shows.
    struct NumberEntry {
        std::string title, unit, note;
        double high{};
        bool zero{};         // Whether zero counts.
        std::string without; // The button that leaves it empty, if it may be.
        std::function<void(std::optional<double>)> done;
        std::string input, error;
        std::optional<double> parse() const;
        std::string range() const;
    } entry;
    void enter(NumberEntry);
    void addKeypad();

    // The Settings page. See ui/settings.cpp.
    HelmSettings own;
    std::filesystem::path ownFile;
    std::string settingsNote; // What the last change still needs.
    void addSettings();
    void addAbout();
    void changeUnits(std::function<void(Units&)>);
    void applyUnits(const Units&);
    void resizeSymbols(double);
    void showSoundings(bool);
    void setMode(Mode);
#ifndef CHART_API_CHART_CAMERA_ONLY
    std::optional<chart::setup::Profile> profile;
    std::vector<std::function<void(nlohmann::json&)>> unsaved; // Edits of the profile
    void saveProfile(std::function<void(nlohmann::json&)> change);
    void applyBoat();
    void allowDownloads(bool);
    void reloadProfile();
#endif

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
        std::optional<uwd::Point> start; // Until it moves, so a tap or a long press is still possible.
        std::optional<gpsd::Clock::time_point> held; // Since then, while a long press is possible.
        Uint32 pressed{}; // The time of the event
    } gesture;
    void press(uwd::Point, Uint32 time);
    void release(uwd::Point, Uint32 time);
    void chartInput(const SDL_Event& event);
    void chartTouch(const SDL_TouchFingerEvent& event);
    void orientDrag(uwd::Point motion);
    void orient(double rotation, double tilt);
    void zoom(double factor, uwd::Point anchor);
    void pan(uwd::Point delta);
    bool shortcut(SDL_Keycode key);
    void reachMob(const SDL_Event& event);
};

inline uwd::Point middle(uwd::Rect r) {
    return {r.x + r.width / 2, r.y + r.height / 2};
}
} // namespace helm
