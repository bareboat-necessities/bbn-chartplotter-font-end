/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "vessel_data/api/preferences.hpp"
#include <chart_api/chart/navigation.hpp>

namespace helm::gpsd {
using Clock = vessel::Clock;
using Utc = chart_api::chart::UtcTime;
using Status = vessel::Status;
using vessel::lifetime;

struct Report {
    Status status = Status::searching;
    chart_api::chart::NavigationState fix{};
    Clock::time_point expires{};
    std::string source;
    vessel::GnssReceiver receiver;
    bool expire(Clock::time_point now);
};

Report adapt(const vessel::Snapshot&, Clock::time_point now);
} // namespace helm::gpsd
