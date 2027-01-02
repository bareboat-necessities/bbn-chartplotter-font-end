/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "devices.hpp"
#include "vessel_data/navigation/heading.hpp"
#include "traffic.hpp"
#include <chrono>
#include <bitset>
#include <functional>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace helm::vessel {
using Clock = std::chrono::steady_clock;
using Utc = std::chrono::system_clock;
inline constexpr auto gpsSource = signalk_mini::FirstConnectorSourceId;
using Event = signalk_mini::NavigationEvent;
inline constexpr auto lifetime = std::chrono::seconds(5);
enum class Status { searching, noFix, valid, stale, disconnected, ambiguous, disabled };
enum class Mode { live, demo, replay };
struct Time {
    Clock::time_point monotonic;
    Utc::time_point utc;
    static Time now() { return {Clock::now(), Utc::now()}; }
};
enum class Protocol { nmea0183, seatalk, ubx, ais };
enum class Transport { serial, tcp, udp };
struct Input {
    signalk_mini::SourceId id; // stable 11..199, unique within this helm
    Protocol protocol;
    Transport transport;
    std::string address;
    int portOrBaud; // Zero requests automatic baud detection on serial ports only.
    int priority{};
    bool independentMotion{};
    int depthOffsetCm{};
    std::optional<uint64_t> depthPeer;
    bool operator==(const Input&) const = default;
};
enum class ProbeState { idle, testing, received, silent, busy, failed, noBaud };
struct ProbeResult {
    ProbeState state{};
    bool open{};
    uint64_t bytes{};
    int baud{}; // Candidate during a scan, confirmed on success.
};
struct Health {
    signalk_mini::SourceId id{};
    bool connected{};
    uint64_t messages{}, errors{}, lastInputUs{};
    uint64_t startedUs{};
    int depthOffsetCm{};
    uint64_t bytes{}, lastAcceptedUs{}, lastPeer{}, lastAisUs{}, aisPeer{};
    std::optional<uint64_t> depthPeer;
    int baud{};
    bool scanning{};
    bool operator==(const Health&) const = default;
};
struct Options {
    Mode mode = Mode::live;
    std::string endpoint, device;
    std::vector<Input> inputs;
    std::string signalk; // optional discovery URL
    std::chrono::milliseconds recovery{};
    int gpsPriority{}, remotePriority{};
    DeviceSources preferred;
    std::function<Time()> clock = Time::now;
    std::filesystem::path record, replay;
    uint64_t limitBytes = 64ull << 20;
    bool paused{};
};
struct Playback {
    std::chrono::microseconds position{};
    double speed = 1;
    bool paused{}, ended{}, error{}, recording{};
    bool pending{}; // A request to record or to stop has no answer yet.
};
// Quantities Mini would select if this connection had the highest priority.
struct Candidate {
    unsigned id;
    std::bitset<signalk_mini::quantity_count> quantities;
    bool operator==(const Candidate&) const = default;
};
struct Snapshot {
    Mode mode = Mode::live;
    Status status = Status::searching;
    std::string endpoint, device;
    signalk_mini::NavigationSnapshot data;
    Clock::time_point captured{};
    std::vector<Health> connections;
    Status gpsStatus{Status::searching};
    std::vector<Candidate> candidates;
    Utc::time_point utc{};
    unsigned preferredHeading{};
    std::string positionFeed; // Signal K feed numbers depend on arrival order.
    std::chrono::microseconds replayOffset{};
    uint64_t replayTick(std::chrono::microseconds position) const {
        // Advance between journal frames, but never subtract across a seek.
        return data.now_us + (position > replayOffset ? (position - replayOffset).count() : 0);
    }
    Heading heading() const;
    bool eligible(unsigned id, Q q) const {
        for (const auto& candidate : candidates)
            if (candidate.id == id && q < Q::Count)
                return candidate.quantities.test(signalk_mini::index_of(q));
        return false;
    }
    const Health* health(unsigned id) const {
        for (const auto& link : connections)
            if (link.id == id) return &link;
        return nullptr;
    }
    int depthOffsetCm() const {
        auto& m = data[Q::DepthTransducerM];
        for (const auto& c : connections)
            if (m.valid && c.id == m.source && (!c.depthPeer || *c.depthPeer == m.peer))
                return c.depthOffsetCm;
        return 0;
    }
    std::optional<double> depth() const {
        if (auto d = value(Q::DepthTransducerM)) return *d + depthOffsetCm() / 100.;
        return {};
    }
    std::optional<double> value(Q q) const {
        if (!data[q].valid) return {};
        return data[q].value;
    }
};
struct Update {
    std::shared_ptr<const Snapshot> snapshot;
    std::vector<Event> events;
    std::uint64_t missed{};
    TrafficUpdate traffic;
    // A seek or recording boundary, distinct from a stalled reader's full snapshot.
    bool discontinuity{};
};

struct Mailbox;
struct Sample {
    std::chrono::microseconds time;
    double value, longitude{};
    signalk_mini::ReceiverId receiver;
    uint64_t segment{};
};

class Subscription {
    friend class Service;
    std::weak_ptr<Mailbox> mailbox;
    std::uint64_t generation{}, cursor{}, trafficCursor{}, epoch{};

  public:
    std::optional<Update> take();
    std::optional<Sample> sample(Q, Utc::time_point,
                                 std::chrono::milliseconds maxGap = std::chrono::seconds(2)) const;
    // Runs on the calling thread, outside the mailbox lock. Safe to unsubscribe inside.
    bool poll(const std::function<void(const Update&)>& consume) {
        auto update = take();
        if (update) consume(*update);
        return update.has_value();
    }
};

class Service {
    std::shared_ptr<Mailbox> mailbox;
    std::jthread worker;

  public:
    ~Service();
    static bool signalKSupported();
    void inspectSources(bool);
    // Serialize lifecycle calls on the application thread. Wake only signals pending data.
    void start(Options, std::function<void()> wake = {});
    void cancel();
    void stop();
    std::shared_ptr<const Snapshot> snapshot() const;
    Subscription subscribe() const;
    Playback playback() const;
    // Record a live session to a new file from now on, or stop with an empty path.
    // The connections stay open. Poll playback() for the outcome. Until it is there
    // another request is refused, so it cannot close a file that is just opening.
    bool record(std::filesystem::path);
    void pause(bool);
    bool speed(double);
    void seek(std::chrono::microseconds);
    bool test(const Input&);
    ProbeResult probe() const;
    void cancelTest();
};
} // namespace helm::vessel
