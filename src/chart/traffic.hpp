/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once

#include "vessel_data/api/traffic.hpp"
#include <chart_api/chart/overlays.hpp>
#include <unordered_map>

namespace helm {
class TrafficLayer {
    using Graphics = chart_api::chart::Overlays;
    using Id = chart_api::chart::OverlayId;
    std::optional<chart_api::chart::GroupId> group;
    std::unordered_map<int32_t, Id> symbols;
    std::unordered_map<Id, int32_t> identities;

public:
    std::unordered_map<int32_t, std::shared_ptr<const vessel::Target>> records;
    std::optional<Id> symbol(int32_t mmsi) const;
    std::optional<int32_t> mmsi(Id id) const;
    bool apply(Graphics&, const vessel::TrafficUpdate&);
};
}
