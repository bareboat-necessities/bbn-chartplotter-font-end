/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "client.hpp"
#include <bit>
#include <cmath>
#include <numbers>
#ifndef CHART_API_CHART_CAMERA_ONLY
#include <chart_api/chart/coordinates.hpp>
#endif

namespace helm::radar {
namespace {
using Bytes = std::span<const std::uint8_t>;
void require(bool ok) {
    if (!ok) throw std::invalid_argument("Malformed RadarMessage");
}
// Mayara RadarMessage.proto has one repeated embedded message and no
// recursion. Bound each field before copying, including unknown extensions.
struct Reader {
    Bytes bytes;
    Bytes read(size_t count) {
        require(count <= bytes.size());
        auto field = bytes.first(count);
        bytes = bytes.subspan(count);
        return field;
    }
    std::uint64_t varint() {
        std::uint64_t v{};
        for (int shift = 0; shift <= 63; shift += 7) {
            auto b = read(1)[0];
            require(shift != 63 || b < 2);
            v |= std::uint64_t(b & 127) << shift;
            if (b < 128) break;
        }
        return v;
    }
    unsigned tag() {
        auto t = varint();
        require(t >= 8 && t <= UINT32_MAX);
        return unsigned(t);
    }
    unsigned number() {
        auto n = varint();
        require(n <= UINT32_MAX);
        return unsigned(n);
    }
    double coordinate() {
        std::uint64_t n{};
        for (int shift = 0; shift < 64; shift += 8) n |= std::uint64_t(read(1)[0]) << shift;
        return std::bit_cast<double>(n);
    }
    void skip(unsigned wire) {
        switch (wire) {
        case 0:
            varint();
            break;
        case 1:
            read(8);
            break;
        case 2:
            read(number());
            break;
        case 5:
            read(4);
            break;
        default:
            require(false);
        }
    }
};
RadarSpoke parse(Reader r, const RadarSource &s) {
    RadarSpoke row;
    std::optional<double> lat, lon;
    while (!r.bytes.empty()) {
        const auto tag = r.tag();
        switch (tag) {
        case 8:
            row.angle = r.number();
            break; // proto3 omits zero
        case 16:
            row.bearing = r.number();
            break;
        case 24:
            row.rangeMeters = r.number();
            break;
        case 32: {
            auto t = r.varint();
            require(t <= 253402300799999ULL);
            row.unixMillis = static_cast<std::int64_t>(t);
            break;
        }
        case 42: {
            auto b = r.read(r.number());
            require(b.size() >= 2 && b.size() <= s.maxSamples && row.samples.empty());
            for (auto i : b) require(i < s.legend.size());
            row.samples.assign(b.begin(), b.end());
            break;
        }
        case 49:
            lat = r.coordinate();
            break;
        case 57:
            lon = r.coordinate();
            break;
        default:
            r.skip(tag & 7);
        }
    }
    require(!row.samples.empty() && row.rangeMeters > 0 && row.rangeMeters <= 500000 && row.angle < s.slots &&
            (!row.bearing || *row.bearing < s.slots));
    if (lat && lon && std::abs(*lat) <= 85.05112878 && std::abs(*lon) <= 180) row.antenna = GeoPosition{*lat, *lon};
    return row;
}
} // namespace

// Withdraw only the fields derived from a lost input. Supplied fields
// remain independent. Never derive a replacement from a later navigation fix.
bool Observation::withdraw(const Navigation &nav) {
    const bool lostHeading = headingEpoch != nav.headingEpoch;
    bool changed = false;
    if (spoke.bearing && spoke.derivedBearing && lostHeading) {
        spoke.bearing.reset();
        changed = true;
    }
    if (spoke.antenna && spoke.derivedAntenna && (lostHeading || originEpoch != nav.originEpoch)) {
        spoke.antenna.reset();
        changed = true;
    }
    return changed;
}

void normalize(Observation &obs, const State &state, RadarTime now, std::int64_t wall) {
    auto &row = obs.spoke;
    row.received = now;
    const auto &nav = state.nav;
    obs.headingEpoch = nav.headingEpoch;
    obs.originEpoch = nav.originEpoch;
    const bool liveTime = row.unixMillis && !state.source.replay && !state.demo;
    const auto age = liveTime ? wall - *row.unixMillis : 0;
    obs.relativeDeadline = now + echoLife - std::chrono::milliseconds(std::clamp<std::int64_t>(age, 0, 4000));
    row.deadline = obs.relativeDeadline;
    if (age < -clockTolerance.count() || age >= 4000) {
        row.antenna.reset();
        row.bearing.reset();
        return;
    }
    auto aligned = [&](std::int64_t t) {
        return liveTime && freshNavigation(t, wall) && std::abs(t - *row.unixMillis) <= clockTolerance.count();
    };
    auto limit = [&](std::int64_t t) {
        const auto age = std::max(0ms, std::chrono::milliseconds(wall - t));
        row.deadline = std::min(row.deadline, now + navLife - age);
    };
    if (!nav.heading || !liveTime) return;
    const auto stamp = std::chrono::milliseconds(*row.unixMillis);
    const auto angle = nav.headings.at(stamp, 2*clockTolerance, vessel::Q::HeadingTrueDeg);
    const auto headingTime = angle ? *row.unixMillis : nav.headingMs;
    if (!aligned(headingTime)) return;
    const auto h = angle ? angle->value * std::numbers::pi / 180 : *nav.heading;
    if (!row.bearing) {
        const auto n = state.source.slots;
        row.bearing = (row.angle + unsigned(std::lround(h * n / (2 * std::numbers::pi)))) % n;
        row.derivedBearing = true;
        limit(headingTime);
    }
    const auto position = nav.positions.at(stamp, 2*clockTolerance, vessel::Q::Position);
    const auto positionTime = position ? *row.unixMillis : nav.positionMs;
    if (!row.antenna && nav.gps && nav.forward && nav.starboard && aligned(positionTime)) {
        const auto gps = position ? GeoPosition{position->value, position->longitude} : *nav.gps;
        const auto distance = std::hypot(*nav.forward, *nav.starboard);
        const auto bearing = h + std::atan2(*nav.starboard, *nav.forward);
#ifdef CHART_API_CHART_CAMERA_ONLY
        // Local tangent plane for small GPS offsets in the lightweight build.
        const double lat = gps.latitude * std::numbers::pi / 180;
        const double f = 1 - .00669437999014 * std::sin(lat) * std::sin(lat);
        const double k = distance * 180 / std::numbers::pi * std::sqrt(f) / 6378137;
        row.antenna = GeoPosition{gps.latitude + k * std::cos(bearing) * f / .99330562000986,
                                  std::remainder(gps.longitude + k * std::sin(bearing) / std::cos(lat), 360.)};
#else
        auto point =
            geodesicDirect({gps.longitude, gps.latitude}, bearing * 180 / std::numbers::pi, distance);
        row.antenna = GeoPosition{point.latitude, point.longitude};
#endif
        row.derivedAntenna = true;
        limit(positionTime);
        limit(headingTime);
    }
}

Returns decode(Bytes bytes, const State &state, RadarTime now, std::int64_t wall, std::uint64_t &sequence) {
    require(bytes.size() <= frameLimit);
    Returns rows;
    Reader r{bytes};
    while (!r.bytes.empty()) {
        const auto tag = r.tag();
        if (tag != 18) {
            r.skip(tag & 7);
            continue;
        }
        require(rows.size() < 512);
        auto &obs = rows.emplace_back();
        obs.spoke = parse({r.read(r.number())}, state.source);
        normalize(obs, state, now, wall);
    }
    require(!rows.empty());
    for (auto &obs : rows) obs.spoke.sequence = ++sequence;
    return rows;
}
} // namespace helm::radar
