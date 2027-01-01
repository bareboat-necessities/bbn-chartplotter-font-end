/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "vessel.hpp"
#include <algorithm>

namespace helm::gpsd {
using namespace chart_api::chart;
using namespace std::chrono;
using vessel::Q;

bool Report::expire(Clock::time_point now) {
    if (status != Status::valid || now < expires) return false;
    fix = {};
    receiver = {};
    status = Status::stale;
    return true;
}

Report adapt(const vessel::Snapshot& view, Clock::time_point now) {
    Report report{view.status};
    report.source = view.endpoint;
    const auto& p = view.data[Q::Position];
    if (!p.valid) return report;
    auto& fix = report.fix;
    auto received = view.captured - microseconds(p.age_us(view.data.now_us));
    report.expires = received + lifetime;
    if (view.mode == vessel::Mode::replay) now = view.captured;
    if (report.expire(now)) return report;
    report.receiver = vessel::positionReceiver(view);
    fix.position = GeoPosition{p.value, p.longitude_deg};
    if (p.utc_us >= 0) fix.timestamp = Utc{microseconds(p.utc_us)};
    fix.sourceAge = std::max(Clock::duration::zero(), now - received);
    fix.horizontalAccuracyMeters = view.value(Q::HorizontalAccuracyM);
    fix.speedOverGroundKnots = view.value(Q::SpeedOverGroundKn);
    fix.courseOverGroundTrue = view.value(Q::CourseTrueDeg);
    const auto heading = view.heading();
    fix.headingTrue = heading.trueDegrees;
    fix.headingMagnetic = view.value(Q::HeadingMagneticDeg);
    fix.magneticVariation = heading.variationEast;
    // A valid RMC can have no GGA quality.
    switch (int(view.value(Q::FixQuality).value_or(1))) {
    case 2:
        fix.fix = FixQuality::differential;
        break;
    case 4:
    case 5:
        fix.fix = FixQuality::enhanced;
        break;
    case 6:
        fix.fix = FixQuality::degraded;
        break;
    default:
        fix.fix = FixQuality::standard;
    }
    return report;
}
} // namespace helm::gpsd
