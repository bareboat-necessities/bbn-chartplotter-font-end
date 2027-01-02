/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#pragma once

#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace helm::alarms {
using Clock = std::chrono::steady_clock;
enum class Condition { mob, storage, gnss, depth, encounter, proximity, distress, anchor, route, radar, monitoring };
enum class Severity { notice, warning, danger, emergency };
enum class Status { active, unavailable, resolved };

struct Key {
    Condition condition;
    std::string source;
    auto operator<=>(const Key&) const = default;
};
struct Event {
    Key key;
    Severity severity;
    std::string message;
    Status status = Status::active;
};
struct Entry {
    Event event;
    Clock::time_point started, changed;
    bool silenced{}, acknowledged{};
    bool audible() const {
        return !silenced && !acknowledged && event.severity >= Severity::warning;
    }
};

// Owned by the event loop. Only the producer can resolve its condition.
// The sound callback receives false to cancel a tone already in progress.
class Service {
  public:
    using Sound = std::function<bool(bool)>;
    explicit Service(Sound audio, std::function<Clock::time_point()> now = Clock::now);
    void report(Event);
    void resolve(const Key&);
    void acknowledge(const Key&);
    void silence();
    void gnss(bool enabled, bool fix);
    void test();
    void tick();
    std::vector<Entry> list() const;
    const std::deque<Entry>& history() const { return past; }
    const Entry* first() const;
    bool soundFailed() const { return failed; }
    size_t revision() const { return changes; }
    size_t size() const { return open.size(); }

  private:
    void record(Entry&);
    void play();
    Sound audio;
    std::function<Clock::time_point()> now;
    std::map<Key, Entry> open;
    std::deque<Entry> past;
    Clock::time_point next{};
    std::optional<Clock::time_point> recovered;
    bool failed{};
    size_t changes{};
};

// The limit and the transducer offset in the unit of depths.
std::string depthReference(double limitMetres, int offsetCm);
class Depth {
    bool shallow{};
  public:
    void sample(Service&, double limit, std::optional<double> metres, int offsetCm);
};
} // namespace helm::alarms
