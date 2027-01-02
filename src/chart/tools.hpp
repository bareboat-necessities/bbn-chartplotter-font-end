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
    std::optional<::chart::MarkStore> store;
    ::chart::MarkStore::Status storage = ::chart::MarkStore::Status::saved;
    ::chart::navigation::Snapshot vessel;
    // Read in the background. Without an answer the count is unknown, not zero.
    struct Library {
        std::optional<chart::PackTask> reading;
        std::optional<size_t> installed;
    } library;
    void readLibrary(chart::Engine&);
    bool pollLibrary(); // Returns whether the answer changed.

    Tools(chart::Engine&, const chart::setup::Profile*);
    ~Tools();
    void restore();
    void save();
    void tick(const State&);
    std::optional<std::chrono::milliseconds> wait() const;
    bool planInput(chart::Engine&, const SDL_Event&, chart::Point size);
};
} // namespace helm
