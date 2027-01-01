/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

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
    fix.hdop.set(0.9, now);
    fix.satellites_used.set(12, now);
    fix.vertical_speed_m_s.set(0.2, now);
    model.gnss.fix_accuracy.horizontal_accuracy_m.set(2.4, now);
    model.sea.speed_kn.set(5.8, now);
    auto& imu = model.ins.imu;
    imu.heading_magnetic_deg.set(49., now);
    imu.heading_rate_lowpass_deg_s.set(-.2, now);
    imu.roll_deg.set(-7.5, now);
    imu.pitch_deg.set(2.8, now);
    model.wind.truewind.speed_kn.set(9.1, now);
    model.wind.true_angle_deg.set(68., now);
    model.wind.truewind.direction_deg.set(105., now);
    model.wind.truewind.direction_magnetic_deg.set(117., now);
    model.sea.depth_m.set(8.2, now);
    model.wind.apparent.speed_kn.set(12.6, now);
    model.wind.apparent.direction_deg.set(42, now);
    for (auto field : {F::GnssFixLatDeg, F::GnssFixLonDeg, F::GnssSpeedKn, F::GnssTrackDeg, F::SeaDepthM,
                       F::GnssHdop, F::GnssSatellitesUsed, F::GnssVerticalSpeedMs, F::GnssFixAccuracyHorizontalM,
                       F::SeaSpeedKn, F::ImuHeadingMagneticDeg, F::ImuRateOfTurnDegS, F::ImuRollDeg, F::ImuPitchDeg,
                       F::WindTrueSpeedKn, F::WindTrueAngleDeg, F::WindTrueDirectionDeg, F::WindTrueDirectionMagneticDeg,
                       F::WindApparentSpeedKn, F::WindApparentDirectionDeg})
        store.mark_changed(field, 1, now);
}
} // namespace helm::vessel
