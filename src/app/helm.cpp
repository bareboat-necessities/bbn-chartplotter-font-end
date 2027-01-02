/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "ui/drawing.hpp"
#include "ui/emergency.hpp"
#include "ui/connections/labels.hpp"

#include <uwd/controls/menu.hpp>
#include <uwd/layout/scroll_view.hpp>
#include <uwd/software_renderer.hpp>

#include <cstdio>
#include <cstdlib>
#ifndef CHART_API_CHART_CAMERA_ONLY
#include <SDL_vulkan.h>
#include "chart/tools.hpp"
#endif
#include <fstream>
#include <utility>
#include <stdexcept>

namespace helm {
using namespace uwd;
namespace {

Layout arrange(Rect screen, Page page, size_t count) {
    Layout a;
    const auto [x, y, w, h] = screen;
    a.scale = std::clamp(std::min(w / 800, h / 480), 1.f, 1.6f);
    const float s = a.scale;
    a.compact = w < 640;
    a.portrait = h > w || w < 570;
    a.modeButton = a.compact ? Rect{w - 175, 0, 90, 48} : Rect{w - 238 * s, 0, 116 * s, 48 * s};
    const float mobWidth = a.compact ? 84 : 110 * s;
    a.mobButton = {w - mobWidth, 0, mobWidth, 48 * s};
    // The status strip is a full touch target. Radar has its own controls there.
    a.body = {0, 48 * s, w, h - (page == Page::radar ? 88 : 96) * s};
    if (page == Page::home || page == Page::radar) return a;
    a.chart = a.body;
    if (page == Page::chart) return a;
    a.instruments = a.body;
    if (a.portrait) {
        const float fraction = page == Page::gauges ? (count > 2 ? .52f : .38f) : (count > 4 ? .32f : .26f);
        a.instruments.height = std::round(a.body.height * fraction);
        a.chart.height -= a.instruments.height;
        a.instruments.y = a.chart.bottom();
    } else {
        const float fraction = page == Page::gauges ? (count > 2 ? .48f : .4f) : .2f;
        a.instruments.width = std::round(w * fraction);
        a.chart.width -= a.instruments.width;
        a.instruments.x = a.chart.right();
    }
    return a;
}
} // namespace

Helm::Helm(SDL_Window* window, std::filesystem::path preference, chart::StorageOptions storage)
    : Helm(window, std::move(preference), Launch{.storage = std::move(storage)}) {}

Helm::Helm(SDL_Window* window, std::filesystem::path preference, const Launch& launch)
    : window(window), preference(std::move(preference)), model{.equipment = launch.equipment, .page = launch.page} {
    limitEditor.overrides = launch.alarmOverrides;
    if (!this->preference.empty()) {
        limitEditor.file = this->preference;
        limitEditor.file += ".alarms.json";
        if (auto limits = alarms::Limits::load(limitEditor.file)) limitEditor.saved = *limits;
        else limitEditor.corrupt = true;
    }
    applyLimits();
    if (!this->preference.empty()) {
        instrumentFile = this->preference;
        instrumentFile += ".instruments.json";
        if (auto layout = dashboard::Layout::load(instrumentFile)) instrumentLayout = std::move(*layout);
        else layoutError = true;
        sensorFile = this->preference;
        sensorFile += ".connections.json";
        auto saved = vessel::Preferences::load(sensorFile);
        if (saved) sensors = std::move(*saved);
        else configError = true;
    }
    std::string saved;
    if (std::ifstream(this->preference) >> saved) {
        for (int i = 0; i < 3; ++i)
            if (saved == modeNames[i]) model.mode = static_cast<Mode>(i);
    }
    if (!this->preference.empty()) {
        ownFile = this->preference;
        ownFile += ".settings.json";
        own = HelmSettings::load(ownFile);
    }
    auto chosen = own.units.value_or(Units{});
    chart::EngineOptions options;
    options.storage = launch.storage;
    options.network.offline = true;
    if (own.symbolScale > 1) options.display.symbolScale = own.symbolScale;
    if (auto file = std::getenv("BBN_CHART_FILE"); file && *file) options.charts.localInputs.emplace_back(file);
#ifndef CHART_API_CHART_CAMERA_ONLY
    // The embedding API defaults this layer off. The engine computes the
    // sun position and fades its shadow out as the chart zooms in.
    options.display.nightShadow = true;
    profile = launch.profile;
    if (profile && profile->complete()) {
        chart::JobRequest job;
        job.configuration = options;
        profile->apply(job, {.network = true, .directory = true});
        options = std::move(job.configuration);
    }
    if (profile) {
        chosen = readUnits(profile->data.at("units"));
        // Charts come from packs, never one by one while sailing. Their
        // manager downloads packs when asked, unless that is off as well.
        options.network.offline = profile->data.at("network").at("mode") == "offline";
        options.network.packsOnly = !options.network.offline;
    }
#endif
    setUnits(chosen);
    options.display.soundingUnits = chosen.depth;
    if (model.equipment.radar) {
        auto radarPrefs = this->preference;
        radarPrefs += ".radar";
        scope.emplace(model.equipment.compass).load(radarPrefs);
    }
    options.portrayal.palette = static_cast<chart::Palette>(model.mode);
    engine = chart::Engine::create(options).value();
    watchCharts();
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_VULKAN) attach();
#endif
    engine->start().value();
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (vulkan) {
        tools = std::make_unique<Tools>(*engine, profile ? &*profile : nullptr);
        tools->readLibrary(*engine);
    }
    if (profile) applyBoat();
    canSetup = tools && profile;
#endif
    recording = launch.record;
    vesselData.start({.mode = vessel::Mode::demo, .record = launch.demo ? recording : std::filesystem::path{}},
                     wakeForData);
    const auto demo = vesselData.snapshot();
    model.readings = demo;
    using vessel::Q;
    const auto& position = demo->data[Q::Position];
    model.boat = {{position.value, position.longitude_deg}, demo->value(Q::SpeedOverGroundKn).value(),
                  int(demo->value(Q::CourseTrueDeg).value())};
    model.heading = model.boat.cog;
    engine->actions().centerOn(model.boat.position).value();
    initial = view();
    initial.metersPerPixel = initialScale;
    reset();
    if (!launch.replay.empty()) {
        model.replay = true;
        receive({});
        awaitingFirstFix = true;
        vesselData.start({.mode = vessel::Mode::replay, .replay = launch.replay}, wakeForData);
        readings = vesselData.subscribe();
        refreshGps();
    }
    refreshCharts();
    rebuild();
}

Helm::~Helm() {
    vesselData.stop();
#ifndef CHART_API_CHART_CAMERA_ONLY
    tools.reset();
#endif
    if (scope) scope->visibility(*engine, false);
    engine->rendering().detach();
    engine->shutdown();
}

void Helm::select(Mode mode) {
    setMode(mode);
    model.panel = Panel::none;
}

void Helm::setMode(Mode mode) {
    auto options = engine->options().snapshot();
    options.portrayal.palette = static_cast<chart::Palette>(mode);
    (void)engine->options().apply(options);
    model.mode = mode;
    std::ofstream file(preference);
    file << modeNames[static_cast<int>(mode)] << '\n';
    file.close();
    if (!file) std::fprintf(stderr, "Could not save display mode\n");
}

void Helm::show(Page page) {
    if (page == Page::radar && !scope) return;
    trail.clear();
    packsTrail.reset();
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (page != model.page) closeQuery();
    if (std::exchange(choosingAnchor, false)) anchorChanged = true;
    if (tools && page != Page::chart && model.page == Page::chart) {
        tools->planner.cancel();
        tools->ruler.cancel();
        tools->packs.hide();
        tools->placement.cancel();
    }
#endif
    if (model.page == Page::radar && page != model.page) {
        scope->save();
        scope->sheet = radar::Sheet::main;
        scope->confirmation.reset();
        if (model.gps && follow && model.position()) centerOnFix();
    }
    if (model.panel==Panel::connections && editor.testing) vesselData.cancelTest();
    model.page = page;
    model.panel = Panel::none;
}

void Helm::open(Panel panel) {
    trail.clear();
    scrolled.erase(panel);
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (query.menu && panel == Panel::none) closeQuery();
    if (panel == Panel::guidance && tools) tools->guidanceError.clear();
    if (panel == Panel::anchor) {
        if (watch.guard()) model.radius = watch.guard()->radius;
        if (!choosingAnchor) anchorSelection.reset();
    }
    if (std::exchange(choosingAnchor, false)) anchorChanged = true;
    if (panel == Panel::mob && tools) {
        requestMob();
        return;
    }
#endif
    if (panel == Panel::mob && !model.mark) {
        refreshGps();
        model.mark = model.position();
    }
    if (model.panel==Panel::connections && editor.testing) vesselData.cancelTest();
    if (panel == Panel::instruments) {
        instrumentEditor = {.draft = instrumentLayout, .numeric = model.page == Page::data};
        if (layoutError) instrumentEditor.message = "Invalid layout. Save to replace.";
    }
    if (panel == Panel::connections) {
        editor = {};
        editor.draft = sensors;
        if (configError) editor.message = "Invalid file. Save replaces it.";
    }
    if (panel == Panel::limits && model.panel != Panel::keypad) {
        limitEditor.draft = limitEditor.saved;
        limitEditor.error.clear();
    }
    if (panel == Panel::alarms) {
        alarmIndex = 0;
        alarmHistory = false;
    }
    model.panel = panel;
}

void Helm::reset() {
    if (model.page == Page::radar) {
        // Drain withdrawals and session changes even between two display ticks.
        scope->tick(*engine, int(model.mode));
        auto antenna = scope->chartOrigin(radar::Clock::now(), liveSession);
        if (antenna && engine->actions().centerOn(*antenna)) {
            const auto camera = view();
            orient(-camera.rotation, -camera.tilt);
            scope->resetNotice.clear();
        } else {
            const auto& channel = scope->secondary ? *scope->secondary : *scope;
            const auto reason = liveSession && channel.simulated() ? "Simulated radar"
                                : !channel.data.online ? "Radar offline"
                                : channel.reason.empty() ? "No registered antenna" : channel.reason;
            scope->resetNotice = "Cannot center · " + reason;
            scope->noticeUntil = radar::Clock::now() + std::chrono::seconds(5);
        }
    } else if (model.gps) {
        const auto camera = view();
        orient(-camera.rotation, -camera.tilt);
        follow = true;
        if (model.position()) centerOnFix();
    } else {
        engine->actions().restore(initial, engine->actions().viewport());
    }
    engine->processEvents();
    ui.invalidate();
}

void Helm::pan(Point delta) {
    follow = false;
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (tools) tools->framing = false;
#endif
    dropLine();
    engine->actions().panByPixels({delta.x, delta.y});
    engine->processEvents();
    ui.invalidate();
}

void Helm::zoom(double factor, Point anchor) {
    awaitingFirstFix = false;
    dropLine();
    engine->actions().zoomAt({anchor.x, anchor.y}, factor);
    engine->processEvents();
    ui.invalidate();
}

bool Helm::shortcut(SDL_Keycode key) {
    if (key == SDLK_ESCAPE || key == SDLK_AC_BACK || key == SDLK_BACKSPACE) {
        if (model.panel == Panel::connections)
            connectionBack();
        else if (model.panel == Panel::instruments && instrumentEditor.picking) {
            instrumentEditor.picking.reset();
            instrumentEditor.changed = true;
        } else if (model.panel == Panel::clearMob)
            open(Panel::mob);
        else if (model.panel != Panel::none)
            leave();
        else if (model.page != Page::home)
            show(Page::home);
        else
            return false;
    }
#ifndef CHART_API_CHART_CAMERA_ONLY
    else if (key == SDLK_F10 && tools && tools->guidanceButton && !choosingAnchor &&
             !area.chart.empty() && model.page != Page::radar &&
             (model.panel == Panel::none || model.panel == Panel::guidance))
        open(model.panel == Panel::guidance ? Panel::none : Panel::guidance);
#endif
    else if (key == SDLK_F9)
        open(model.panel == Panel::anchor ? Panel::none : Panel::anchor);
    else if (key == SDLK_F7)
        openTraffic();
    else if (key == SDLK_F8)
        open(model.panel == Panel::alarms ? Panel::none : Panel::alarms);
    else if (key == SDLK_HOME)
        show(Page::home);
    else if (key == SDLK_d)
        open(model.panel == Panel::modes ? Panel::none : Panel::modes);
    else if (model.panel == Panel::none) {
        if (key == SDLK_1) show(Page::chart);
        if (key == SDLK_2) show(Page::gauges);
        if (key == SDLK_3) show(Page::data);
        if (key == SDLK_4) show(Page::radar);
        if (!area.chart.empty()) {
            switch (key) {
            case SDLK_PLUS:
            case SDLK_KP_PLUS:
            case SDLK_EQUALS: zoom(2, middle(area.chart)); break;
            case SDLK_MINUS:
            case SDLK_KP_MINUS: zoom(.5, middle(area.chart)); break;
            case SDLK_LEFT: pan({48, 0}); break;
            case SDLK_RIGHT: pan({-48, 0}); break;
            case SDLK_UP: pan({0, 48}); break;
            case SDLK_DOWN: pan({0, -48}); break;
            case SDLK_q: orient(-15, 0); break;
            case SDLK_e: orient(15, 0); break;
            case SDLK_w: orient(0, 5); break;
            case SDLK_s: orient(0, -5); break;
            case SDLK_r: reset(); break;
            }
        }
    }
    return true;
}

bool Helm::handle(const SDL_Event& event) {
    if (event.type == SDL_QUIT) return false;
    // A recording error or end of replay can arrive without a new reading.
    if (event.type == SDL_USEREVENT && (model.replay || !recording.empty())) ui.invalidate();
    if (event.type == SDL_APP_WILLENTERBACKGROUND) gesture = {};
    bool resized = false;
    if (event.type == SDL_WINDOWEVENT) {
        resized = event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED;
        if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            gesture = {};
            if (steering.confirming || steering.guiding()) {
                steering.cancelGuide();
                steering.confirming = false;
                pilotChanged = true;
            }
        }
        if (event.window.event == SDL_WINDOWEVENT_MINIMIZED || event.window.event == SDL_WINDOWEVENT_HIDDEN) {
            gesture = {};
            hidden = true;
            if (scope) scope->visibility(*engine, false);
        }
        if (event.window.event == SDL_WINDOWEVENT_RESTORED || event.window.event == SDL_WINDOWEVENT_SHOWN) {
            hidden = false;
            resized = true;
        }
        if (event.window.event == SDL_WINDOWEVENT_EXPOSED) ui.invalidate();
    }
    // A printable keydown precedes SDL_TEXTINPUT. Give the focused editor
    // both events, even when it doesn't consume the keydown itself.
    const bool keyDown = event.type == SDL_KEYDOWN;
    const auto key = keyDown ? event.key.keysym.sym : SDLK_UNKNOWN;
    const auto mods = keyDown ? event.key.keysym.mod : 0;
    const bool field = (keyDown || event.type == SDL_TEXTINPUT) && ui.text_request();
    bool typing = field;
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (keyDown && tools && model.page == Page::chart && model.panel == Panel::none && !tools->mob.active())
        typing |= tools->planner.typing() || tools->packs.open();
#endif
    if (emergencyShortcut(event) || (!typing && key == SDLK_m && !(mods & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))) {
        if (!event.key.repeat) {
            open(Panel::mob);
            if (model.panel == Panel::mob) rebuild();
        }
        return true;
    }
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (!field && tools && toolInput(event)) return true;
#endif
    if (keyDown && !field) {
        const bool arrow = key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_UP || key == SDLK_DOWN;
        const bool orientation = key == SDLK_q || key == SDLK_e || key == SDLK_w || key == SDLK_s;
        if (event.key.repeat && !arrow && !orientation) return true;
        // Without focus, Depot offers the key to each widget in insertion order.
        // Only activate the control that the keyboard user can see highlighted.
        const bool activate = key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE;
        if (activate && (!ui.focused() || !ui.focus_visible())) return true;
    }
    const auto before = model;
    reachMob(event);
    if (event.type == SDL_FINGERDOWN) gesture.held.reset(); // Two fingers ask for something else.
    if (field && (key == SDLK_ESCAPE || key == SDLK_AC_BACK))
        ui.focus(nullptr);
    else if (!input.handle(event) && !typing) {
        if (event.type == SDL_KEYDOWN) {
            if (!shortcut(event.key.keysym.sym)) return false;
        } else {
            chartInput(event);
        }
    }

    // Replace the controls only after Depot has finished dispatching the gesture.
#ifndef CHART_API_CHART_CAMERA_ONLY
    const bool refreshAnchor = std::exchange(anchorChanged, false);
#else
    const bool refreshAnchor = false;
#endif
    const bool editingRadar = scope && scope->sheet == radar::Sheet::source && ui.text_request();
    if (std::exchange(trafficChanged, false) || refreshAnchor ||
        std::exchange(instrumentEditor.changed, false) || std::exchange(editor.changed, false) ||
        (scope && scope->rebuild && !editingRadar) || resized || before.page != model.page ||
        before.panel != model.panel ||
        before.mode != model.mode || before.mark != model.mark)
        rebuild();
    return true;
}

// An open list covers everything, and a first tap beside it only closes it. MOB cannot wait for a second.
void Helm::reachMob(const SDL_Event& event) {
    Point at;
    if (event.type == SDL_FINGERDOWN)
        at = {event.tfinger.x * ui.bounds().width, event.tfinger.y * ui.bounds().height};
    else if (event.type == SDL_MOUSEBUTTONDOWN && event.button.which != SDL_TOUCH_MOUSEID)
        at = {float(event.button.x), float(event.button.y)};
    else
        return;
    if (!area.mobButton.contains(at)) return;
    const auto menu = [&]() -> Menu* {
        for (const auto& child : ui.children())
            if (auto* found = dynamic_cast<Menu*>(child.get()); found && found->is_open()) return found;
        return nullptr;
    };
    while (auto* open = menu()) open->close();
}

bool Helm::prepareToClose() {
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (tools) {
        if (auto saved = tools->planner.keep(); !saved) {
            settings = false;
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Cannot save route", saved.error().message.c_str(), window);
            return false;
        }
    }
#endif
    return true;
}

bool Helm::needsClock() const {
    if (model.gps) return true;
#ifndef CHART_API_CHART_CAMERA_ONLY
    // Demo charts also need a fresh sun position when left at world scale.
    return nightShadowVisible();
#else
    return false;
#endif
}

void Helm::refreshRadar() {
    if (hidden) return;
    if (model.page == Page::radar && radar::Clock::now() >= scope->nextTick) {
        scope->tick(*engine, static_cast<int>(model.mode));
        // A connection status update must not remove a focused server field.
        if (scope->rebuild && !(scope->sheet == radar::Sheet::source && ui.text_request())) rebuild();
        ui.invalidate();
    }
}

bool Helm::render() {
    if (liveSession && !model.replay && !hidden && model.panel == Panel::status) {
        if (steering.update()) ui.invalidate();
    } else if (liveSession && !model.replay && model.panel == Panel::pilot && !hidden) {
        const bool changed = steering.update();
        const bool heading = pilotHeading();
        if (!heading) steering.confirming = false;
        if (changed || heading != hadHeading || pilotChanged) {
            hadHeading = heading;
            pilotChanged = false;
            rebuild();
        }
    }
    if (hidden) return false;
    refreshGps();
    // Rebuild only the chooser when a receiver appears or changes. An
    // open placement draft stays bound to the original physical receiver.
    if (model.panel == Panel::connections && editor.page == ConnectionEditor::Page::antennas &&
        editor.listed != antennaSources()) {
        if (editor.list) editor.offset = editor.list->offset();
        rebuild();
    }
    if (needsClock() && gpsd::Clock::now() >= clockRefresh) {
        auto utc = std::chrono::system_clock::now();
        clockRefresh = gpsd::Clock::now() + std::chrono::duration_cast<gpsd::Clock::duration>(
            std::chrono::floor<std::chrono::minutes>(utc) + std::chrono::minutes(1) - utc);
        ui.invalidate();
    }
    if (model.panel == Panel::connections && (liveSession || editor.testing) &&
        vessel::Clock::now() - editor.now >= std::chrono::milliseconds(500)) {
        editor.now = vessel::Clock::now();
        ui.invalidate();
    }
    refreshRadar();
#ifndef CHART_API_CHART_CAMERA_ONLY
    pollHold();
    pollQuery();
    if (tools) { pollSearch(); pollForecast(); updateTools(); }
#endif
    // Status changes repaint the widgets in place. They must never rebuild them.
    if (const auto now = gpsd::Clock::now(); aging(now) && now >= nextAge) {
        const bool seconds = model.panel == Panel::status || now - *lastFix < std::chrono::minutes(1);
        nextAge = now + std::chrono::seconds(seconds ? 1 : 15);
        ui.invalidate();
    }
    if (refreshCharts()) ui.invalidate();
    for (const auto& update : checkUpdates) update();
    const bool changed = ui.update(ReadingClock::now());
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (vulkan) {
        auto& render = engine->rendering();
        engine->processEvents();
        render.update().value();
        engine->processEvents();
        if (refreshCharts()) ui.invalidate(); // For the next frame.
        if (!changed && !render.needsFrame()) return false;
        auto result = render.renderFrame();
        if (drawError) std::rethrow_exception(drawError);
        if (!result) throw std::runtime_error(result.error().message);
        return result.value();
    }
#endif
    if (!changed) return false;
    auto* surface = SDL_GetWindowSurface(window);
    if (!surface) throw std::runtime_error(SDL_GetError());
    if (!frame || frame->w != surface->w || frame->h != surface->h) {
        frame.reset(SDL_CreateRGBSurfaceWithFormat(0, surface->w, surface->h, 32, SDL_PIXELFORMAT_RGBA32));
        if (!frame) throw std::runtime_error(SDL_GetError());
    }
    render_software(
        ui.draw_list(), default_font(),
        {static_cast<Uint8*>(frame->pixels), frame->w, frame->h, static_cast<std::size_t>(frame->pitch)});
    if (SDL_BlitSurface(frame.get(), nullptr, surface, nullptr) || SDL_UpdateWindowSurface(window))
        throw std::runtime_error(SDL_GetError());
    return true;
}

void Helm::snapshot(const std::filesystem::path& path) {
    auto saved = engine->rendering().snapshot(path);
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (drawError) std::rethrow_exception(drawError);
#endif
    if (!saved) throw std::runtime_error(saved.error().message);
}

int Helm::timeout() const {
    if (hidden) return -1;
    int wait = sdl2_wait_timeout(ui.next_wakeup(), ReadingClock::now());
    auto limit = [&](auto when) {
        int ms = static_cast<int>(std::clamp<std::int64_t>(
            std::chrono::ceil<std::chrono::milliseconds>(when - radar::Clock::now()).count(), 0, 60000));
        if (wait < 0 || ms < wait) wait = ms;
    };
    if (model.panel == Panel::connections && (liveSession || editor.testing))
        limit(editor.now + std::chrono::milliseconds(500));
    if (model.page == Page::radar) limit(scope->nextTick);
    if (needsClock()) limit(clockRefresh);
    if (aging(gpsd::Clock::now())) limit(nextAge);
    else if (liveSession && !model.replay && lastFix) limit(*lastFix + fixQuiet);
    if (!model.replay && model.gps && model.gps->status == gpsd::Status::valid) limit(model.gps->expires);
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (const auto deadline = queryDeadline()) limit(*deadline);
#endif
    if (vulkan) {
#ifndef CHART_API_CHART_CAMERA_ONLY
        if (auto delay = tools->wait()) limit(radar::Clock::now() + *delay);
#endif
        if (auto deadline = engine->rendering().nextDeadline()) limit(*deadline);
    }
    return wait;
}

void Helm::rebuild() {
    if (model.panel != Panel::pilot) {
        steering.confirming = false;
        steering.cancelGuide();
    }
    instrumentUpdates.clear();
    checkUpdates.clear();
    if (auto* list = std::exchange(pageList, nullptr)) scrolled[listPanel] = list->offset();
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (tools) {
        tools->updateGuidance = {};
        if (model.panel != Panel::search) tools->search.cancel();
    }
    queryView = {};
    hereList = foundList = nullptr;
    foundButton = nullptr;
#endif
    gesture = {};
    ui.pointer_cancel();
    while (!ui.children().empty()) ui.remove(*ui.children().back());
    int width, height;
    SDL_GetWindowSize(window, &width, &height);
    int fw = width, fh = height;
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (vulkan) {
        SDL_Vulkan_GetDrawableSize(window, &fw, &fh);
    } else
#endif
    {
        auto* surface = SDL_GetWindowSurface(window);
        if (!surface) throw std::runtime_error(SDL_GetError());
        fw = surface->w;
    }
    input.fit_window(window, fw);
    if (scope) scope->rebuild = false;
    ui.set_theme(palette(model.mode));
    std::vector<vessel::Q> slots;
    if (model.page == Page::gauges || model.page == Page::data)
        slots = instrumentLayout.visible(model.page == Page::data, model.equipment);
    area = arrange(ui.bounds(), model.page, slots.size());
    const bool radarPage = model.page == Page::radar;
    if (radarPage) {
        scope->layout(area.body);
        area.chart = scope->chart;
    }
    if (scope) scope->visibility(*engine, radarPage && !hidden && model.panel != Panel::sleeping);
    ui.set_background_visible(!vulkan || model.page == Page::home || area.chart.empty());
    vesselData.inspectSources(model.panel==Panel::connections &&
        (editor.page==ConnectionEditor::Page::sources || editor.preferring));
    editor.list = nullptr;
    ui.set_insets({});
    const bool translated = model.panel == Panel::connections || model.panel == Panel::status ||
                            model.panel == Panel::settings || model.panel == Panel::about || model.panel == Panel::keypad ||
                            model.panel == Panel::search || model.panel == Panel::details || model.panel == Panel::here;
    ui.set_language(translated ? boat::language() : Language::en);
    if (fullPage(model.panel)) {
        area.body.height = ui.bounds().height - area.body.y;
        switch (model.panel) {
        case Panel::instruments: addInstrumentEditor(); break;
        case Panel::connections: addConnections(); break;
        case Panel::settings: addSettings(); break;
        case Panel::about: addAbout(); break;
#ifndef CHART_API_CHART_CAMERA_ONLY
        case Panel::search: addSearch(); break;
        case Panel::details: addDetails(); break;
#endif
        default: addStatusPage();
        }
        addHeader();
        return;
    }
    if (model.page == Page::home)
        addHome();
    else {
        const chart::Point size{double(width), double(height)};
        if (!vulkan) engine->rendering().resize({size, size}).value();
        const auto r = area.chart;
        if (!r.empty()) {
            if (vulkan) engine->rendering().update().value();
            engine->rendering().setViewport({r.x, r.y, r.width, r.height}).value();
        }
        engine->processEvents();
        if (!r.empty()) addChart();
        if (radarPage) addRadar();
        if (!area.instruments.empty()) addInstruments(slots);
    }
    if (model.panel != Panel::none) {
        // The page stays visible under the sheet, but Tab cannot go behind it.
        for (const auto& child : ui.children())
            if (auto* button = dynamic_cast<Control*>(child.get())) button->set_enabled(false);
        addPanel();
    }
    addHeader();
}
} // namespace helm
