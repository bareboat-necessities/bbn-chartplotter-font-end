#pragma once
#include "vessel_data/core/model.hpp"
#include <mutex>
#include "vessel_data/api/history.hpp"
#include <condition_variable>

namespace helm::vessel {
// Only the owner writes. Each consumer independently drains discrete Mini events
// and takes the newest immutable frame, even if other consumers have stalled.
struct Mailbox {
    std::mutex mutex;
    std::shared_ptr<const Snapshot> current;
    std::uint64_t generation{}, cursor{};
    std::array<Event, Selection::EventLimit> events{};
    std::array<Series, signalk_mini::quantity_count> history;
    TrafficLog traffic;
    std::condition_variable_any testRequested;
    uint64_t probeSequence{};
    std::optional<Input> request;
    ProbeResult probe;
    bool pending{};
    bool publish(Model&, Time);
};
} // namespace helm::vessel
