#pragma once
#include "vessel_data/api/service.hpp"
#include <signalk_mini/model_store.hpp>

namespace helm::vessel {
using Store = signalk_mini::ModelStore<double>;
using Selection = signalk_mini::NavigationState<double>;
inline constexpr auto gpsSource = signalk_mini::FirstConnectorSourceId;
inline std::uint64_t micros(Time time) {
    // Reserve room to backdate a fix even at system boot.
    return std::chrono::duration_cast<std::chrono::microseconds>(time.monotonic.time_since_epoch() + lifetime)
        .count();
}
void simulate(Store&, std::uint64_t now);
struct Gpsd;
class Model {
    std::unique_ptr<Gpsd> gps;

  public:
    Selection selection;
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
