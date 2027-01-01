/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "vessel_data/core/model.hpp"
#include "network/utc.hpp"
#include <signalk_mini/gpsd_input.hpp>
#include <algorithm>

namespace helm::vessel {
using namespace std::chrono;
using namespace signalk_mini;

// GPSD's device names are scoped to a WATCH session. Never choose between
// multiple receivers on the same daemon without an explicit device pin.
struct Gpsd {
    std::string pin;
    std::optional<std::string> observed;
    GpsdInput<double> input;
    Utc::time_point watermark{};
    explicit Gpsd(Store& store, std::string device)
        : pin(std::move(device)), input(store, pin.empty() ? nullptr : pin.c_str(), false, false) {
        input.on_connected();
    }
    ReceiverId receiver() const {
        return {gpsSource, pin.empty() && observed && !observed->empty() ? 1u : 0u};
    }
};

Model::Model(std::string device) {
    store.set_navigation(&selection);
    traffic.attach(store.model().ais.targets);
    selection.set_freshness(Q::Position, duration_cast<microseconds>(lifetime).count() - 1);
    gps = std::make_unique<Gpsd>(store, std::move(device));
}
Model::~Model() = default;

void Model::disconnect(Time time) {
    gps->input.on_disconnected(micros(time));
    store.disconnect(gpsSource, micros(time));
    gps->observed.reset();
    gps->watermark = {};
    status = Status::disconnected;
}

bool Model::read(std::string_view line, Time time) {
    // Gate the envelope before Mini commits it. Mini accepts standalone
    // motion and lacks a per-instance UTC clock with context.
    JsonDocument doc;
    if (line.size() >= gpsd::DefaultMaxRecordLength || deserializeJson(doc, line.data(), line.size()))
        return false;
    const auto msg = doc.as<JsonObjectConst>();
    if (msg["class"] != "TPV" || (gps->observed && status == Status::ambiguous)) return false;
    std::string device = msg["device"] | "";
    if (device.size() >= 128 || (!gps->pin.empty() && device != gps->pin)) return false;
    auto now = micros(time);
    auto reject = [&](Status reason) {
        selection.invalidate(gps->receiver(), Q::Position, now);
        status = reason;
        return true;
    };
    if (gps->observed && device != *gps->observed) return reject(Status::ambiguous);
    gps->observed = device;
    const auto id = gps->receiver();
    selection.connection(id, LinkState::Connected, now);
    if (msg["mode"] != 2 && msg["mode"] != 3) {
        gps->watermark = std::max(gps->watermark, time.utc);
        return reject(Status::noFix);
    }
    auto stamp = time.utc;
    if (msg["time"].is<JsonVariantConst>()) {
        std::string iso = msg["time"] | "";
        auto ms = network::timestamp(iso);
        if (!ms) return reject(Status::noFix);
        stamp = Utc::time_point{milliseconds{ms}};
        if (stamp > time.utc + 1s) return reject(Status::noFix);
        if (stamp <= time.utc - lifetime) return reject(Status::stale);
        if (iso.ends_with("+00:00")) doc["time"] = iso.substr(0, iso.size() - 6) + "Z";
    }
    if (stamp < gps->watermark) return false;
    const auto previous = selection.latest(id, Q::Position);
    bool same = previous.valid && stamp == gps->watermark;
    bool pair = msg["lat"].is<JsonVariantConst>() || msg["lon"].is<JsonVariantConst>();
    if (!pair && !same) return false;
    if (pair && (!msg["lat"].is<double>() || !msg["lon"].is<double>() ||
                 std::abs(msg["lat"].as<double>()) > 90 || std::abs(msg["lon"].as<double>()) > 180))
        return reject(Status::noFix);

    // Apply helm limits in wire units. Mini owns field decoding, units,
    // receiver history, complementary updates and selection.
    auto limit = [&](const char* key, double exclusive) {
        const auto value = msg[key].as<double>();
        if (!(value >= 0 && value < exclusive)) doc.remove(key);
    };
    limit("speed", 1000);
    limit("eph", 1e7);
    const auto track = msg["track"].as<double>();
    if (track == 360)
        doc["track"] = 0;
    else
        limit("track", 360);
    constexpr Q dependent[] = {Q::SpeedOverGroundKn, Q::CourseTrueDeg, Q::HorizontalAccuracyM};
    std::array<uint64_t, std::size(dependent)> revisions;
    for (size_t i = 0; i < revisions.size(); ++i)
        revisions[i] = selection.latest(id, dependent[i]).revision;
    std::string record;
    serializeJson(doc, record);
    record += '\n';
    const auto age = duration_cast<microseconds>(std::max(time.utc - stamp, Utc::duration::zero()));
    const auto receipt = same ? previous.received_us : now - std::min<uint64_t>(now, age.count());
    if (!gps->input.feed_octets(reinterpret_cast<const uint8_t*>(record.data()), record.size(), gpsSource,
                                receipt))
        return false;
    if (!same) {
        for (size_t i = 0; i < revisions.size(); ++i) {
            const auto q = dependent[i];
            auto sample = selection.latest(id, q);
            if (sample.valid && sample.revision == revisions[i]) selection.invalidate(id, q, now);
        }
    }
    gps->watermark = stamp;
    status = Status::valid;
    return true;
}

Snapshot Model::snapshot(Time time) {
    auto frame = store.snapshot(micros(time));
    const auto fix = selection.latest(gps->receiver(), Q::Position);
    if (status == Status::valid && (!fix.valid || microseconds(fix.age_us(frame.now_us)) >= lifetime))
        status = Status::stale;
    auto aggregate = frame[Q::Position].valid ? Status::valid : status;
    if (aggregate == Status::disabled && frame[Q::Position].revision) aggregate = Status::stale;

    // Only changed targets from the remote client count as Signal K traffic.
    // A local update, stale sweep or eviction is not evidence of reception.
    for (auto& link : connections) {
        if (link.id != 200) continue;
        if (!link.connected) {
            link.lastAisUs = 0;
            continue;
        }
        const auto& targets = store.model().ais.targets;
        for (auto [mmsi, event] : traffic.dirty) {
            if (event != ship_data_model::AisEvent::Updated) continue;
            auto slot = targets.find(mmsi);
            if (slot < 0) continue;
            const auto& target = targets.targets[slot];
            if (target.source.value == ship_data_model::SensorSource::signalk)
                link.lastAisUs = std::max({link.lastAisUs, target.last_dynamic_update_us,
                                           target.last_static_update_us});
        }
    }
    ModelChange unused;
    while (store.changes().pop(unused)) {
    }
    const unsigned feed = unsigned(frame[Q::Position].source) - 200;
    return {mode,       aggregate,
            endpoint,   gps->observed.value_or(gps->pin),
            frame,      time.monotonic,
            connections, status, {}, time.utc, preferredHeading,
            feed < remoteLabels.size() ? remoteLabels[feed] : std::string{}};
}
} // namespace helm::vessel
