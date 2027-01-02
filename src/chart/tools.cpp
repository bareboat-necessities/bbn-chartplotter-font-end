/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "chart/tools.hpp"
#include "ui/status.hpp"
#include <chart_api/chart/sources.hpp>
#include <algorithm>
#include <iostream>

namespace helm {
using namespace std::chrono_literals;
using ::chart::app::RoutePlanner;
namespace widgets = ::chart::widgets;
namespace route = ::chart::route;

Helm::Tools::Tools(chart::Engine& engine, const chart::setup::Profile* profile)
    : packs(
          engine.options().snapshot().network.offline,
          [&engine](const auto& request, std::stop_token stop, std::ostream& log) {
              return engine.storage().processPacks(request, stop, log);
          },
          engine.storage().noaaAgreement()) {
    cache = engine.options().snapshot().storage.cacheDirectory;
    if (cache.empty()) cache = ::chart::defaultCacheDirectory();
    terms = engine.storage().noaaAgreement();
    if (profile) adopt(*profile);
}

void Helm::Tools::adopt(const chart::setup::Profile& profile) {
    packs.setAgreement(profile.acceptedNoaa(terms), [file = profile.file, terms = terms] {
        chart::setup::Profile::rememberNoaa(file, terms);
    });
    packs.setAutoRelief(profile.data.at("setup").value("autoRelief", false));
    const auto vessel = profile.vessel();
    // Missing margins must never be interpreted as confirmed zero clearances.
    const auto& margins = profile.data.at("routing");
    const bool complete = vessel.lengthMeters && vessel.beamMeters && vessel.draftMeters && vessel.airDraftMeters &&
                          margins.contains("underKeelClearanceMeters") &&
                          margins.contains("overheadClearanceMeters");
    const auto type = profile.data.at("vessel").value("type", "");
    planner.useBoat(profile.routing(), complete,
                    type == "Catamaran"                                          ? route::Hull::catamaran
                    : type.empty() || type == "Sailing yacht" || type == "Other" ? route::Hull::sail
                                                                                 : route::Hull::motor,
                    profile.data.at("units").value("dimensions", "m") == "ft");
}

Helm::Tools::~Tools() {
    if (library.reading) library.reading->operation.cancel();
    if (library.measuring) library.measuring->operation.cancel();
    if (updates.task) updates.task->operation.cancel();
    save();
}

void Helm::Tools::readLibrary(chart::Engine& engine) {
    if (library.reading) library.reading->operation.cancel();
    if (library.measuring) library.measuring->operation.cancel();
    library.reading.reset();
    library.measuring.reset();
    if (auto task = engine.storage().installedPacks()) library.reading = std::move(task).value();
    if (auto task = engine.storage().cacheStatus()) library.measuring = std::move(task).value();
}

void Helm::Tools::checkUpdates(chart::Engine& engine) {
    if (updates.task) return;
    updates = {.state = Updates::State::failed};
    auto task = engine.storage().checkForUpdates();
    if (!task) updates.problem = task.error().message;
    else {
        updates.state = Updates::State::checking;
        updates.task = std::move(task).value();
    }
}

bool Helm::Tools::pollLibrary() {
    const auto ended = [](const chart::Operation& operation) {
        using enum chart::OperationState;
        const auto state = operation.state();
        return state != queued && state != running && state != paused;
    };
    bool changed = false;
    if (library.reading && ended(library.reading->operation)) {
        library.installed.reset();
        library.outdated = library.expired = library.bytes = 0;
        if (const auto report = library.reading->result()) {
            library.installed = 0;
            for (const auto& pack : report.value()->packs) {
                if (pack.installedRevision.empty()) continue;
                *library.installed += pack.type == "vector" || pack.type == "virtual";
                library.outdated += pack.outdated;
                library.expired += pack.installedExpired;
                library.bytes += pack.installedBytes;
            }
        }
        library.reading.reset();
        changed = true;
    }
    if (library.measuring && ended(library.measuring->operation)) {
        library.cache.reset();
        if (const auto report = library.measuring->result()) library.cache = report.value()->retainedBytes;
        library.measuring.reset();
        changed = true;
    }
    if (updates.task) changed = true; // Its progress shows.
    if (updates.task && ended(updates.task->operation)) {
        using enum Updates::State;
        const auto report = updates.task->result();
        updates.state = report ? known
                        : updates.task->operation.state() == chart::OperationState::cancelled ? cancelled : failed;
        updates.at = gpsd::Clock::now();
        if (report) {
            for (const auto& pack : report.value()->packs)
                if (chart::packUpdate(pack)) {
                    ++updates.count;
                    updates.bytes += chart::transferBytes(pack);
                }
        } else if (report.error().code == chart::ErrorCode::network) updates.problem = tr("No internet, or no answer");
        else updates.problem = report.error().message;
        updates.task.reset();
    }
    return changed;
}

// Only the live GPS session may read or replace a real emergency mark.
void Helm::Tools::restore() {
    if (store) return;
    store.emplace(cache);
    if (const auto& saved = store->initial()) mob.restore(*saved);
}

void Helm::Tools::save() {
    if (store) storage = store->update(mob.mark());
}

void Helm::Tools::tick(const State& model) {
    const auto now = gpsd::Clock::now();
    auto& state = vessel.state;
    if (auto point = model.position()) {
        vessel.received = model.gps && !model.replay ? model.gps->expires - gpsd::lifetime : now;
        vessel.staleAfter = gpsd::lifetime;
        state.position = ::chart::navigation::Position{point->latitude, point->longitude};
        state.valid = true;
        state.courseTrue = model.course();
        if (auto speed = model.speed())
            state.speedMetresPerSecond = *speed * 1852 / 3600;
        else
            state.speedMetresPerSecond.reset();
        if (model.gps) {
            state.headingTrue = model.gps->fix.headingTrue;
            state.headingMagnetic = model.gps->fix.headingMagnetic;
            state.variationEast = model.gps->fix.magneticVariation;
        }
    } else {
        // Preserve the last fix and its age. MOB labels stale fixes and rejects
        // those older than the maximum age, including after disconnects.
        state.valid = false;
    }
    mob.tick(vessel, now);
}

std::optional<std::chrono::milliseconds> Helm::Tools::wait() const {
    auto delay = mob.wait();
    auto limit = [&](auto ms) {
        if (!delay || ms < *delay) delay = ms;
    };
    if (storage != ::chart::MarkStore::Status::saved) limit(100ms);
    if (packs.waiting() || library.reading || library.measuring || updates.task) limit(200ms);
    if (search.pending) limit(50ms);
    if (planner.pending())
        limit(50ms);
    else if (planner.reviewing())
        limit(1000ms);
    return delay;
}

bool Helm::chartBusy() const {
    return tools->mob.active() || tools->packs.open() || tools->ruler.open() || tools->planner.open();
}

void Helm::requestMob() {
    refreshGps();
    auto& t = *tools;
    t.tick(model);
    t.mob.trigger();
    ui.invalidate();
}

void Helm::launchRoutes() {
    tools->ruler.setOpen(false);
    tools->planner.show(*engine);
    ui.invalidate();
}

bool Helm::Tools::planInput(chart::Engine& engine, const SDL_Event& event, chart::Point size) {
    const auto mods = event.type == SDL_KEYDOWN ? event.key.keysym.mod : SDL_GetModState();
    if (planner.typing() || !(mods & KMOD_CTRL)) return false;
    if (event.type == SDL_KEYDOWN && !(mods & KMOD_ALT)) return false;
    if (event.type == SDL_KEYDOWN && !event.key.repeat) {
        auto key = event.key.keysym.sym;
        if (key == SDLK_q)
            planner.show(engine);
        else if (key == SDLK_l)
            planner.restore(engine);
        else if (key == SDLK_ESCAPE)
            planner.clear(engine);
        else if (key == SDLK_TAB || key == SDLK_s)
            return planner.review(engine, key == SDLK_s);
        else if (key == SDLK_o)
            planner.ownship(engine);
        else if (key == SDLK_p || key == SDLK_m)
            planner.choose(engine, key == SDLK_p);
        else if (key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_i || key == SDLK_g)
            planner.inspect(engine, key == SDLK_LEFT ? -1 : key == SDLK_RIGHT ? 1 : 0, key == SDLK_g);
        else if (key == SDLK_BACKSPACE)
            planner.edit(engine, RoutePlanner::Edit::removeLast);
        else if (key == SDLK_z)
            planner.edit(engine, RoutePlanner::Edit::undo);
        else if (key == SDLK_y)
            planner.edit(engine, RoutePlanner::Edit::redo);
        else if (key == SDLK_r)
            planner.edit(engine, RoutePlanner::Edit::reverse);
        else if (key == SDLK_v)
            planner.edit(engine, RoutePlanner::Edit::validate);
        else if (key == SDLK_e)
            planner.edit(engine, RoutePlanner::Edit::useRoute);
        else if (key == SDLK_RETURN) {
            auto p = ::chart::toGeographic(engine.actions().view().center);
            planner.mark(engine, {p.latitude, p.longitude}, mods & KMOD_SHIFT);
        } else
            return false;
    } else if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT && size.x > 0 &&
               size.y > 0) {
        const auto view = engine.actions().view();
        auto p = ::chart::toGeographic(::chart::ChartCoordinates(view, size, size)
                                           .projectedAtScreen({double(event.button.x), double(event.button.y)}));
        planner.mark(engine, {p.latitude, p.longitude}, SDL_GetModState() & KMOD_SHIFT);
    } else
        return false;
    return true;
}

void Helm::requestSetup() {
    if (!canSetup || chartBusy() || model.panel == Panel::confirmSetup) return;
    if (watch.guard() || topAlarm()) visit(Panel::confirmSetup);
    else settings = true;
}

bool Helm::toolInput(SDL_Event event) {
    auto& t = *tools;
    if (event.type == SDL_KEYDOWN && !event.key.repeat) {
        const auto key = event.key.keysym;
        if (key.sym == SDLK_F4 && model.panel == Panel::none) {
            openForecast();
            rebuild();
            return true;
        }
        if (key.sym == SDLK_F3 && model.page == Page::chart && model.panel == Panel::none) {
            if (canQuery()) queryChart(middle(area.chart));
            return true;
        }
        if (key.sym == SDLK_F6) {
            requestSetup();
            if (model.panel == Panel::confirmSetup) rebuild();
            return true;
        }
    }
    const auto pointer = widgets::pointerEvent(event, {ui.bounds().width, ui.bounds().height});
    if (pointer) {
        const auto b = area.mobButton;
        if (pointer->phase == widgets::PointerEvent::Phase::down &&
            b.contains({float(pointer->position.x), float(pointer->position.y)})) {
            refreshGps();
            t.tick(model);
        }
        if (t.mob.headerInput(*pointer, {b.x, b.y, b.right(), b.bottom()})) {
            ui.invalidate();
            return true;
        }
    }
    if (event.type == SDL_WINDOWEVENT &&
        (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST || event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)) {
        t.placement.cancel();
        t.helmPress.reset();
        t.mob.handle(event);
    }
    if (choosingAnchor || model.page != Page::chart || model.panel != Panel::none) return false;

    const auto r = area.chart;
    const chart::Point size{r.width, r.height};
    if (pointer) {
        const auto p = pointer->position;
        // The same UI must get both halves of a press, even when a chart
        // dialog consumes releases or a drag crosses the chart boundary.
        if (t.helmPress) {
            using Step = widgets::PointerOwner::Step;
            const auto action = t.helmPress->follow(*pointer);
            if (action == Step::up || action == Step::lost) t.helmPress.reset();
            if (action == Step::up || action == Step::move) return false;
        }
        const uwd::Point screen{float(p.x), float(p.y)};
        if (pointer->phase == widgets::PointerEvent::Phase::down && (!r.contains(screen) || ui.covers(screen))) {
            t.helmPress.emplace(*pointer);
            return false;
        }
        // The engine's presentation is clipped to the chart, below the helm header.
        if (pointer->finger) {
            event.tfinger.x = (p.x - r.x) / r.width;
            event.tfinger.y = (p.y - r.y) / r.height;
        } else if (event.type == SDL_MOUSEMOTION) {
            event.motion.x -= int(r.x);
            event.motion.y -= int(r.y);
        } else if (event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP) {
            event.button.x -= int(r.x);
            event.button.y -= int(r.y);
#if SDL_VERSION_ATLEAST(2, 26, 0)
        } else if (event.type == SDL_MOUSEWHEEL) {
            event.wheel.mouseX -= int(r.x);
            event.wheel.mouseY -= int(r.y);
#endif
        }
    }
    const bool navigating = gesture.button || !gesture.fingers.empty();
    bool handled = false;
    if (t.mob.active()) {
        handled = t.mob.handle(event) || t.mob.escape(event);
        if (!handled && t.mob.placing() && pointer) {
            auto local = widgets::pointerEvent(event, size);
            if (local && t.placement.released(*local, navigating) &&
                r.contains({float(pointer->position.x), float(pointer->position.y)}))
                handled = t.mob.place(local->position);
        }
    } else if (!t.planner.typing() && t.packs.handle(event, size)) {
        handled = true;
    } else if (!t.packs.open()) {
        if (!t.ruler.open() &&
            (t.planInput(*engine, event, size) || t.planner.handle(*engine, event, size, navigating) ||
             t.planner.chartTap(event, size, navigating))) {
            if (std::exchange(t.planner.chartData, false)) t.packs.showViewport();
            handled = true;
        } else if (!t.planner.open() && t.ruler.handle(event, view())) {
            if (t.ruler.takeRoute()) t.planner.convert(*engine, t.ruler.points());
            handled = true;
        }
    }
    if (handled) {
        gesture = {};
        ui.invalidate();
    }
    return handled;
}

void Helm::refreshMarkStorage() {
    auto& t = *tools;
    t.save();
    using Status = ::chart::MarkStore::Status;
    const auto warning = t.storage == Status::unsaved ? MobWarning::unsaved
                       : t.storage == Status::removalFailed ? MobWarning::removalFailed : MobWarning::none;
    if (std::exchange(model.mobWarning, warning) != warning) ui.invalidate();
}

void Helm::updateTools() {
    auto& t = *tools;
    t.tick(model);
    if (t.mob.takeShow()) {
        t.planner.cancel();
        t.ruler.setOpen(false);
        t.packs.hide();
        show(Page::chart);
        t.framing = t.forceFrame = true;
        follow = false;
        t.busy = model.mobActive = true;
        rebuild();
    }
    if (!t.mob.active()) t.framing = false;
    refreshMarkStorage();
    if (t.packs.tick()) engine->rendering().requestFrame();
    if (t.pollLibrary()) ui.invalidate();
    if (t.planner.finish(*engine)) engine->rendering().requestFrame();
    if (auto target = std::exchange(t.planner.locate, {})) {
        follow = false;
        (void)engine->actions().centerOn(*target);
    }
    if (packsTrail && !t.packs.open()) {
        auto back = *std::exchange(packsTrail, {});
        t.readLibrary(*engine);
        if (t.updates.state == Tools::Updates::State::known) t.updates = {}; // Some may be installed by now.
        if (model.panel == Panel::none) {
            trail = std::move(back);
            leave();
            rebuild();
        }
    }
    if (t.busy != chartBusy() || model.mobActive != t.mob.active()) {
        t.busy = chartBusy();
        if (t.busy) closeQuery(); // Their consoles need the room.
        model.mobActive = t.mob.active();
        rebuild();
    }

    refreshGuidance();
    const bool allow = !choosingAnchor && model.page == Page::chart && model.panel == Panel::none;
    const auto size = engine->actions().viewport();
    const auto palette = static_cast<::chart::ChartPalette>(model.mode);
    auto& renderer = *engine->rendering().presentation();
    t.mob.layout({.size = size, .view = view(), .palette = palette, .bottom = size.y, .allow = allow});
    if (allow && t.framing && !t.mob.placing() && t.mob.panel().valid() && !gesture.button &&
        gesture.fingers.empty()) {
        auto next = t.mob.framed(view(), size, {8, 8, size.x - 8, t.mob.panel().south - 8},
                                 std::exchange(t.forceFrame, false));
        if (next != view()) {
            engine->actions().restore(next, size);
            t.mob.layout({.size = size, .view = next, .palette = palette, .bottom = size.y, .allow = allow});
        }
    }
    if (auto batch = t.mob.draw()) {
        engine->rendering().requestFrame();
        const bool drawn = renderer.applyOverlayBatch(std::move(batch->chart)).rejected.empty();
        if (!renderer.applyUiBatch(std::move(batch->ui)).rejected.empty() || !drawn) t.mob.reject();
    }
    t.mob.presented(renderer.unavailableUi());

    const bool editing = allow && !t.mob.active() && !t.packs.open();
    chart::MeasureTool::Frame frame{.size = size,
                                    .view = view(),
                                    .palette = palette,
                                    .bottom = size.y,
                                    .button = {9, 16 + 48 * area.scale, 57, 64 + 48 * area.scale},
                                    .allow = editing && !t.planner.open(),
                                    .routes = true};
    t.ruler.layout(frame);
    if (auto batch = t.ruler.draw()) {
        auto applied = renderer.applyOverlayBatch(std::move(batch->chart));
        if (!applied.rejected.empty()) renderer.applyOverlayBatch(t.ruler.reject(applied.rejected));
        renderer.applyUiBatch(std::move(batch->ui));
    }
    if (t.ruler.presented(renderer.unavailableUi())) engine->rendering().requestFrame();
    frame.allow = editing && !t.ruler.open();
    frame.button = {};
    t.planner.layout(renderer, frame);
    std::optional<chart::GeoPoint> boat;
    if (auto p = model.position()) boat = chart::GeoPoint{p->longitude, p->latitude};
    t.packs.draw(renderer, size, palette, view(), boat);
}
} // namespace helm
