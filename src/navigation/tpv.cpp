#include "gpsd.hpp"
#include "network/utc.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>

namespace helm::gpsd {
using namespace std::chrono;
using namespace chart_api::chart;
bool Report::expire(Clock::time_point now) {
    if (status != Status::valid || now < expires) return false;
    fix = {};
    status = Status::stale;
    return true;
}

std::optional<Report> Decoder::read(std::string_view line, Utc utc, Clock::time_point now) {
    auto j = nlohmann::json::parse(line, nullptr, false);
    if (!j.is_object() || !j.contains("class") || j["class"] != "TPV") return {};
    auto number = [&](const char *key) -> std::optional<double> {
        if (!j.contains(key) || !j[key].is_number()) return {};
        double value = j[key].get<double>();
        if (!std::isfinite(value)) return {};
        return value;
    };
    auto id = j["device"].is_string() ? j["device"].get<std::string>() : std::string{};
    if (!device.empty() && id != device && last.status == Status::valid && now < last.expires) return {};
    auto invalid = [&](Status status) { return last = Report{status}; };
    auto mode = number("mode");
    if (mode != 2 && mode != 3) {
        // Reject delayed fixes from before the loss, even across display ticks.
        watermark = std::max(watermark, utc);
        return invalid(Status::noFix);
    }
    // GPSD reports speed in metres per second and track relative to true north.
    // Track is never vessel heading.
    auto stamp = utc;
    if (j.contains("time")) {
        if (!j["time"].is_string()) return invalid(Status::noFix);
        auto ms = network::timestamp(j["time"].get<std::string>());
        auto wall = duration_cast<milliseconds>(utc.time_since_epoch()).count();
        if (!ms || ms > wall + 1000) return invalid(Status::noFix);
        if (ms <= wall - duration_cast<milliseconds>(lifetime).count()) return invalid(Status::stale);
        stamp = Utc{milliseconds(ms)};
    }
    if (stamp < watermark) return {};
    auto lat = number("lat"), lon = number("lon");
    bool same = last.status == Status::valid && stamp == watermark && id == device;
    if (!lat && !lon && !same && !j.contains("lat") && !j.contains("lon")) return {};
    if (!same || j.contains("lat") || j.contains("lon")) {
        if (!lat || !lon || std::abs(*lat) > 90 || std::abs(*lon) > 180) return invalid(Status::noFix);
        if (!same) {
            last = Report{Status::valid};
            auto age = std::max(utc - stamp, Utc::duration::zero());
            last.expires = now + duration_cast<Clock::duration>(lifetime - age);
        }
        last.fix.position = GeoPosition{*lat, *lon};
    }
    device = id;
    watermark = stamp;
    last.fix.timestamp = stamp;
    last.fix.fix = FixQuality::standard;
    if (auto v = number("speed"); v && *v >= 0 && *v < 1000) last.fix.speedOverGroundKnots = *v * 3600 / 1852;
    if (auto v = number("track"); v && *v >= 0 && *v <= 360) last.fix.courseOverGroundTrue = *v == 360 ? 0 : *v;
    if (auto v = number("eph"); v && *v >= 0 && *v < 1e7) last.fix.horizontalAccuracyMeters = *v;
    last.expire(now);
    return last;
}
} // namespace helm::gpsd
