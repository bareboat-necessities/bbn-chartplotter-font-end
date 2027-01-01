/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "vessel_data/api/service.hpp"
#include "vessel_data/traffic/feed.hpp"

namespace helm::vessel {
using Store = signalk_mini::ModelStore<double>;
using Selection = signalk_mini::NavigationState<double>;
// A Signal K connection owns a range of feed IDs. Rank the complete range,
// without creating slots for feeds that have never reported.
inline void applyPreferences(Selection& selection, const DeviceSources& sources) {
    for (size_t i = 0; i < signalk_mini::quantity_count; ++i) {
        auto q = static_cast<Q>(i);
        auto id = sources[deviceFor(q)];
        selection.prefer_sources(q, id, id == 200 ? 211 : id);
    }
}
inline std::uint64_t micros(Time time) {
    return std::chrono::duration_cast<std::chrono::microseconds>(time.monotonic.time_since_epoch()).count();
}
void simulate(Store&, std::uint64_t now);
struct Gpsd;
class Model {
    std::unique_ptr<Gpsd> gps;

  public:
    std::vector<Health> connections;
    Selection selection;
    unsigned preferredHeading{};
    TrafficFeed traffic;
    Store store;
    Status status = Status::searching;
    std::string endpoint;
    std::vector<std::string> remoteLabels;
    Mode mode = Mode::live;
    explicit Model(std::string device = {});
    ~Model();
    bool read(std::string_view line, Time);
    void disconnect(Time);
    Snapshot snapshot(Time);
};
} // namespace helm::vessel
