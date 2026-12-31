#include "vessel_data/core/model.hpp"

namespace helm::vessel {
void simulate(Store& store, std::uint64_t now) {
    using F = signalk_mini::ModelField;
    auto& model = store.model();
    auto& fix = model.gnss.fix;
    fix.fix_lon_deg.set(-74.536333333, now);
    fix.fix_lat_deg.set(38.234333333, now);
    fix.speed_kn.set(6.4, now);
    fix.track_deg.set(38, now);
    model.sea.depth_m.set(8.2, now);
    model.wind.apparent.speed_kn.set(12.6, now);
    model.wind.apparent.direction_deg.set(42, now);
    for (auto field : {F::GnssFixLatDeg, F::GnssFixLonDeg, F::GnssSpeedKn, F::GnssTrackDeg, F::SeaDepthM,
                       F::WindApparentSpeedKn, F::WindApparentDirectionDeg})
        store.mark_changed(field, 1, now);
}
} // namespace helm::vessel
