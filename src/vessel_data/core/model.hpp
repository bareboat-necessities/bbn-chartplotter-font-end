#pragma once
#include "vessel_data/api/service.hpp"
#include "vessel_data/traffic/feed.hpp"

namespace helm::vessel {
using Store = signalk_mini::ModelStore<double>;
using Selection = signalk_mini::NavigationState<double>;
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
    TrafficFeed traffic;
    Store store;
    Status status = Status::searching;
    std::string endpoint;
    Mode mode = Mode::live;
    explicit Model(std::string device = {});
    ~Model();
    bool read(std::string_view line, Time);
    void disconnect(Time);
    Snapshot snapshot(Time);
};
} // namespace helm::vessel
