/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include <chart_api/chart/radar.hpp>
#include "vessel_data/api/history.hpp"
#include <nlohmann/json.hpp>
#include <chrono>
#include <deque>
#include <mutex>
#include <map>
#include <functional>
#include <span>
#include <thread>

namespace helm::radar {
using namespace std::chrono_literals;
using namespace chart_api::chart;
using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;
inline constexpr auto echoLife = 4s, navLife = 2s;
inline constexpr auto clockTolerance = 500ms;
inline std::int64_t utcMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}
inline bool freshNavigation(std::int64_t timestamp, std::int64_t wall) {
    return timestamp > 0 && timestamp <= wall + clockTolerance.count() &&
           std::chrono::milliseconds(wall - timestamp) < navLife;
}
inline constexpr size_t frameLimit = 2 * 1024 * 1024;
struct Navigation {
    std::optional<double> heading, course; // radians, true
    std::optional<GeoPosition> gps;
    std::optional<double> forward, starboard; // both required even if zero
    std::int64_t headingMs{}, positionMs{}, courseMs{};
    // A loss and recovery may both occur between consecutive display ticks.
    std::uint64_t headingEpoch{}, originEpoch{};
    // Optional Signal K GNSS quality. Providers without this path still
    // use position validity and time alignment.
    std::int64_t fixMs{};          // Order quality messages independently of GPS samples.
    std::int64_t fixRecoveredMs{}; // Earliest position and course after a lost fix.
    bool fixInvalid{};
    vessel::Series headings, positions;
    std::string headingSource, positionSource;
};
struct Observation {
    RadarSpoke spoke;
    RadarTime relativeDeadline{};
    bool submitted{};
    std::uint64_t headingEpoch{}, originEpoch{};
    bool withdraw(const Navigation &);
};
using Returns = std::vector<Observation>;
struct State {
    std::vector<std::string> roots;
    std::string connection = "Disconnected", command;
    Json radars = Json::object(), definitions = Json::object(), values = Json::object(), targets = Json::object(),
         alarms = Json::object();
    struct TargetTime {
        uint64_t observedUs{};
        uint64_t incarnation{};
        std::optional<int64_t> utcMs;
        bool operator==(const TargetTime&) const = default;
    };
    std::map<std::string, TargetTime> targetTimes;
    RadarSource source;
    Navigation nav;
    bool online{}, demo{}, authorized{}, targetsSupported{};
    std::uint64_t rejected{}, dropped{}, bytes{};
    double range{};
    bool rewindReplay(std::int64_t latest, std::int64_t stamp);
    bool writable(const std::string &key) const;
    std::string power() const;
};
struct Selection {
    std::string root, id; // empty root selects local simulation
    bool operator==(const Selection &) const = default;
};
struct Notification {
    std::string name, state, message;
    std::int64_t stamp{};
    bool clear() const { return state == "normal"; }
};
enum class Monitoring { connecting, live, lost, excluded };
struct AlarmUpdates {
    Monitoring status = Monitoring::connecting;
    std::deque<Notification> changes;
};
// A fixed channel, independent of the display client. No control or spoke API.
class AlarmStream {
public:
    explicit AlarmStream(Selection);
    AlarmUpdates take();

private:
    std::mutex mutex;
    AlarmUpdates pending;
    std::jthread worker;
    void run(std::stop_token, const Selection&);
};
struct Intent {
    std::string key;
    Json body;
    enum Action { control, acquire, cancel } action = control;
};
bool safeKey(const std::string &);
void discover(State &, const Json &);
void capabilities(State &, const Json &, const Selection &);
void delta(State &, const Json &, const std::string &id, std::int64_t wall = utcMillis(), bool useCompass = true);
std::optional<Notification> notification(const Json& update, const Json& item, const std::string& id,
                                         std::int64_t wall);
bool allowed(const State &, const Intent &);
Returns decode(std::span<const std::uint8_t>, const State &, RadarTime, std::int64_t nowMs,
               std::uint64_t &sequence);
void normalize(Observation &, const State &, RadarTime, std::int64_t nowMs);
struct Update {
    State state;
    std::deque<Returns> batches;
};
// One worker per selected channel. Consumer bits are independent of the
// connection epoch so switching between nonempty masks doesn't reconnect.
class Client {
public:
    explicit Client(bool useCompass = true) : useCompass(useCompass) {}
    const bool useCompass;
    enum Consumer { ppi = 1, overlay = 2, settings = 4 };
    void display(Selection, unsigned mask);
    void authorize(bool);
    bool send(Intent);
    Update take();

private:
    std::mutex mutex;
    Selection selected;
    unsigned consumers{};
    std::uint64_t epoch{};
    Update pending;
    size_t queued{};
    std::optional<Intent> intent;
    std::jthread worker;
    void run(std::stop_token);
    void session(std::stop_token, Selection, std::uint64_t, bool visible);
};
} // namespace helm::radar
