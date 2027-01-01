/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "vessel_data/api/traffic.hpp"
#include <signalk_mini/model_store.hpp>
#include <deque>
#include <unordered_map>

namespace helm::vessel {
struct TrafficFeed {
    using Table = ship_data_model::AisTargetTableData<double>;
    std::unordered_map<int32_t, ship_data_model::AisEvent> dirty;
    const Table* targets{};
    std::unordered_map<int32_t, Activation> activations;
    uint64_t lastSweep{};
    int32_t own{};
    void attach(Table&);
    void tick(signalk_mini::ModelStore<double>&, uint64_t now);
};

class TrafficLog {
    uint64_t sequence{};
    std::deque<TargetChange> log;

  public:
    std::unordered_map<int32_t, std::shared_ptr<const Target>> live;
    void flush(TrafficFeed&, const TrafficFeed::Table&);
    void apply(const TargetChange&);
    TrafficUpdate since(uint64_t& cursor, bool reset = false) const;
};
} // namespace helm::vessel
