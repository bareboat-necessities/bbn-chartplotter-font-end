#pragma once
#include "vessel_data/core/model.hpp"
#include <mutex>
#include <condition_variable>
#include "vessel_data/api/history.hpp"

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
    uint64_t epoch{};
    Playback state;
    std::condition_variable_any control;
    std::optional<std::chrono::microseconds> seek;
    bool pending{};
    bool commit(Snapshot, Time);
    void event(const Event&);
    bool publish(Model&, Time);
};
} // namespace helm::vessel
