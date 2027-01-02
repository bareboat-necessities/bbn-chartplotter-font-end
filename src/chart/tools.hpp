/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "app/helm.hpp"
#include "weather/forecast.hpp"
#include <chart_api/chart/queries.hpp>
#include "ui/man_overboard.hpp"
#include "ui/mark_store.hpp"
#include "ui/route/planner.hpp"
#include <chart_api/chart/tools/pack_manager.hpp>
#include <chart_api/chart/tools/profile.hpp>

namespace helm {
// All chart tools use coordinates local to the active chart viewport.
struct Helm::Tools {
    forecast::Panel forecast;
    struct Objects {
        std::string name, message;
        size_t category{}, index{}, offset{};
        std::optional<chart::QueryTask<chart::FoundObjects>> pending;
        std::shared_ptr<const chart::FoundObjects> results;
        chart::PickResult pick;
        std::vector<std::string> lines;
        std::optional<chart::GeoPosition> location;
        size_t size() const { return results ? results->objects.size() : pick.features.size(); }
        void cancel() {
            if (pending) pending->operation.cancel();
            pending.reset();
        }
        ~Objects() { cancel(); }
    } objects;
    ::chart::ManOverboard mob;
    ::chart::route::Tap placement;
    std::optional<::chart::widgets::PointerOwner> helmPress;
    ::chart::app::RoutePlanner planner;
    chart::MeasureTool ruler;
    chart::PackManager packs;
    bool framing{}, forceFrame{}, busy{};
    std::optional<chart::RouteNavigationState> route;
    std::string guidanceError;
    std::function<void()> updateGuidance;
    bool guidanceButton{};
    std::filesystem::path cache;
    std::string terms; // Of NOAA charts
    std::optional<::chart::MarkStore> store;
    ::chart::MarkStore::Status storage = ::chart::MarkStore::Status::saved;
    ::chart::navigation::Snapshot vessel;
    // Read in the background. Without an answer a number is unknown, not zero.
    struct Library {
        std::optional<chart::PackTask> reading;
        std::optional<chart::CacheTask> measuring;
        std::optional<size_t> installed; // Chart packs
        size_t outdated{}, expired{};    // Of all packs
        std::uint64_t bytes{};
        std::optional<std::uint64_t> cache;
    } library;
    void readLibrary(chart::Engine&);
    // What the publishers offer. Only asked for, never by itself.
    struct Updates {
        enum class State { unknown, checking, known, cancelled, failed } state{};
        std::optional<chart::PackTask> task;
        size_t count{};
        std::uint64_t bytes{};
        std::string problem;
        gpsd::Clock::time_point at{};
    } updates;
    void checkUpdates(chart::Engine&);
    bool pollLibrary(); // Returns whether an answer changed.

    Tools(chart::Engine&, const chart::setup::Profile*);
    void adopt(const chart::setup::Profile&); // Boat, routes and agreements
    ~Tools();
    void restore();
    void save();
    void tick(const State&);
    std::optional<std::chrono::milliseconds> wait() const;
    bool planInput(chart::Engine&, const SDL_Event&, chart::Point size);
};
} // namespace helm
