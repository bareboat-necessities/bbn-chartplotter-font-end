/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "network/utc.hpp"
#include "client.hpp"
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace helm::radar {
namespace {
void check(bool valid) {
    if (!valid) throw std::invalid_argument("Invalid radar API response");
}
unsigned bounded(const Json &n, unsigned max) {
    check(n.is_number_unsigned() && n.get<std::uint64_t>() <= max);
    return n.get<unsigned>();
}
using network::timestamp;
void fields(const Json &item, std::initializer_list<const char *> keys, Json::value_t expected) {
    for (auto key : keys)
        if (item.contains(key)) {
            auto &field = item.at(key);
            if (expected == Json::value_t::number_float)
                check(field.is_number() && std::abs(field.get<double>()) < 1e12);
            else
                check(field.type() == expected);
        }
}
void definition(const Json &d) {
    check(d.is_object());
    fields(d, {"isReadOnly", "hasAuto", "hasAutoAdjustable", "hasEnabled"}, Json::value_t::boolean);
    fields(d, {"name", "dataType", "units", "category"}, Json::value_t::string);
    fields(d, {"minValue", "maxValue", "stepValue", "maxDistance"}, Json::value_t::number_float);
    if (d.contains("validValues")) {
        auto &list = d.at("validValues");
        check(list.is_array() && list.size() <= 512);
        for (auto &v : list) check(v.is_number() && std::abs(v.get<double>()) < 1e12);
    }
    if (d.contains("descriptions")) {
        check(d.at("descriptions").is_object());
        for (auto &name : d.at("descriptions")) check(name.is_string());
    }
}
void controlValue(const Json &v) {
    check(v.is_object());
    fields(v, {"auto", "enabled", "allowed"}, Json::value_t::boolean);
    fields(v, {"timestamp", "units"}, Json::value_t::string);
    fields(v, {"autoValue", "startDistance", "endDistance", "endValue"}, Json::value_t::number_float);
    if (v.contains("value"))
        check(v.at("value").is_string() ||
              (v.at("value").is_number() && std::abs(v.at("value").get<double>()) < 1e12));
}
void targetValue(const Json &t) {
    check(t.is_object());
    auto state = t.value("status", "");
    check(state == "acquiring" || state == "tracking" || state == "lost");
    if (t.contains("position")) {
        const auto &p = t.at("position");
        check(p.is_object());
        fields(p, {"latitude", "longitude", "bearing", "distance"}, Json::value_t::number_float);
        check(std::abs(p.value("latitude", 0.)) <= 90 && std::abs(p.value("longitude", 0.)) <= 180);
    }
    if (t.contains("danger")) {
        check(t.at("danger").is_object());
        fields(t.at("danger"), {"cpa", "tcpa"}, Json::value_t::number_float);
    }
}
void fixQuality(Navigation &nav, const Json &value, std::int64_t t) {
    if (t && t < nav.fixMs) return;
    if (t) nav.fixMs = t;
    const bool valid = t && value == true;
    if (nav.fixInvalid && valid) nav.fixRecoveredMs = t;
    nav.fixInvalid = !valid;
    if (nav.fixInvalid) {
        nav.gps.reset();
        nav.positions = {};
        nav.course.reset();
        ++nav.originEpoch;
    }
}
void navigation(Navigation &nav, std::string path, const Json &value, std::int64_t t, const std::string& source) {
    if ((path == "navigation.position" || path == "navigation.courseOverGroundTrue") &&
        (nav.fixInvalid || (t && t < nav.fixRecoveredMs)))
        return;
    if (path == "navigation.position" && (!t || t >= nav.positionMs)) {
        nav.positionMs = t;
        nav.gps.reset();
        if (t && value.is_object()) {
            auto lat = value.value("latitude", 999.), lon = value.value("longitude", 999.);
            if (std::abs(lat) <= 85 && std::abs(lon) <= 180) nav.gps = GeoPosition{lat, lon};
        }
        if (!nav.gps || nav.positionSource != source) {
            nav.positions = {};
            ++nav.originEpoch;
        }
        nav.positionSource = source;
        if (nav.gps) nav.positions.add({std::chrono::milliseconds(t), nav.gps->latitude, nav.gps->longitude}, navLife);
    }
    auto angle = [&](auto &a, auto &time) {
        if (t && t < time) return;
        time = t;
        a.reset();
        if (t && value.is_number() && value >= 0 && value <= 2 * std::numbers::pi) a = value.get<double>();
    };
    if (path == "navigation.headingTrue" && (!t || t >= nav.headingMs)) {
        angle(nav.heading, nav.headingMs);
        if (!nav.heading || nav.headingSource != source) {
            nav.headings = {};
            ++nav.headingEpoch;
        }
        nav.headingSource = source;
        if (nav.heading) nav.headings.add({std::chrono::milliseconds(t), *nav.heading * 180 / std::numbers::pi}, navLife);
    }
    if (path == "navigation.courseOverGroundTrue") angle(nav.course, nav.courseMs);
}
} // namespace
bool safeKey(const std::string &s) {
    return !s.empty() && s.size() <= 96 &&
           s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == s.npos;
}
void discover(State &state, const Json &list) {
    const auto v = list.at("version").get<std::string>();
    unsigned major{}, minor{}, patch{};
    int len = 0;
    if (std::sscanf(v.c_str(), "%4u.%4u.%4u%n", &major, &minor, &patch, &len) != 3 || major != 3 ||
        len != int(v.size()))
        throw std::domain_error("Incompatible Radar API");
    const auto &map = list.at("radars");
    check(map.is_object() && map.size() <= 64);
    for (auto &[key, r] : map.items()) {
        check(safeKey(key) && r.is_object() && r.value("name", "").size() <= 256);
        fields(r, {"replay"}, Json::value_t::boolean);
        fields(r, {"brand"}, Json::value_t::string);
    }
    state.radars = map;
}
void capabilities(State &state, const Json &c, const Selection &sel) {
    RadarSource s;
    s.id = sel.root + "/" + sel.id;
    s.replay = state.radars.at(sel.id).value("replay", false);
    s.slots = bounded(c.at("spokesPerRevolution"), 8192);
    s.maxSamples = bounded(c.at("maxSpokeLength"), 4096);
    s.sparse = c.value("hasSparseSpokes", false);
    check(s.slots >= 4 && s.maxSamples >= 2 && s.slots * s.maxSamples <= 8 * 1024 * 1024);
    auto &l = c.at("legend");
    const auto &pixels = l.at("pixels");
    check(pixels.is_array() && pixels.size() >= 2 && pixels.size() <= 256);
    for (auto &pixel : pixels) {
        auto &color = pixel.at("color");
        RadarColor p;
        if (color.is_string()) {
            auto str = color.get<std::string>();
            check(str.size() == 9 && str[0] == '#');
            unsigned v{};
            auto result = std::from_chars(str.data() + 1, str.data() + 9, v, 16);
            check(result.ec == std::errc{} && result.ptr == str.data() + 9);
            p.red = v >> 24;
            p.green = v >> 16;
            p.blue = v >> 8;
            p.alpha = v;
        } else {
            p.red = bounded(color.at("r"), 255);
            p.green = bounded(color.at("g"), 255);
            p.blue = bounded(color.at("b"), 255);
            p.alpha = bounded(color.at("a"), 255);
        }
        auto type = pixel.value("type", "normal");
        p.kind = type == "history"              ? EchoKind::history
                 : type == "dopplerApproaching" ? EchoKind::approaching
                 : type == "dopplerReceding"    ? EchoKind::receding
                 : type == "targetBorder" || (l.contains("targetBorder") && l["targetBorder"] == s.legend.size())
                     ? EchoKind::targetBorder
                     : EchoKind::intensity;
        s.legend.push_back(p);
    }
    s.legend.front() = {};
    auto defs = c.at("controls");
    auto &ranges = c.at("supportedRanges");
    check(defs.is_object() && defs.size() <= 256 && ranges.is_array() && ranges.size() <= 512);
    for (auto &v : ranges) check(v.is_number() && v > 0 && v <= 500000);
    for (auto &[key, d] : defs.items()) {
        check(safeKey(key));
        definition(d);
    }
    if (defs.contains("range") && !defs["range"].contains("validValues")) defs["range"]["validValues"] = ranges;
    state.source = std::move(s);
    state.definitions = std::move(defs);
}
std::optional<Notification> notification(const Json& update, const Json& item, const std::string& id,
                                         std::int64_t wall) {
    const auto path = item.at("path").get<std::string>();
    const auto prefix = "notifications.radar." + id + ".";
    if (!path.starts_with(prefix)) return {};
    auto name = path.substr(prefix.size());
    if (name.empty() || name.size() > 128 || name.find('/') != name.npos) return {};
    const auto& value = item.at("value");
    if (!value.is_null() && (!value.is_object() || !value.contains("state") || value.dump().size() > 8192))
        return {};
    fields(value, {"state", "message", "timestamp"}, Json::value_t::string);
    auto state = value.is_null() ? "normal" : value.value("state", "");
    const auto stamp = value.contains("timestamp") ? timestamp(value.at("timestamp")) :
                                                     timestamp(update.value("timestamp", ""));
    if (state.empty()) return {};
    // A cached active alarm may be long-lived. A missing or fast source
    // clock must neither suppress it nor prevent later trustworthy clears.
    const bool trusted = stamp > 0 && stamp <= wall + clockTolerance.count();
    if (state == "normal" && (!trusted || wall - stamp > 30000)) return {};
    return Notification{name, state, value.is_null() ? name : value.value("message", name), trusted ? stamp : wall};
}

void delta(State &state, const Json &msg, const std::string &id, std::int64_t wall, bool useCompass) {
    const std::string base = "radars." + id + ".", notification = "notifications.radar." + id + ".";
    if (!msg.contains("updates")) return;
    for (auto &update : msg.at("updates")) {
        for (auto field : {"meta", "values"}) {
            if (!update.contains(field)) continue;
            bool meta = std::string_view(field) == "meta";
            const auto time = timestamp(update.value("timestamp", ""));
            const bool validClock = state.source.replay || time <= wall + clockTolerance.count();
            // SignalK Mini puts fixValid after position in the same update
            // and can later revoke the fix without withdrawing position.
            if (!meta && validClock)
                for (auto &item : update.at(field))
                    if (item.at("path") == "navigation.gnss.fixValid")
                        fixQuality(state.nav, item.at("value"), time);
            for (auto &item : update.at(field)) {
                auto path = item.at("path").get<std::string>();
                // Some providers send cached values even for unsubscribed paths.
                if (!useCompass && path == "navigation.headingTrue") continue;
                auto &v = item.at("value");
                auto put = [&](Json &map, std::string key, bool remove) {
                    check(key.size() <= 128);
                    if (remove || v.is_null())
                        map.erase(key);
                    else {
                        check(v.is_object() && (map.contains(key) || map.size() < 512) && v.dump().size() <= 8192);
                        if (!meta && map.contains(key) && v.contains("timestamp") &&
                            timestamp(v.value("timestamp", "")) < timestamp(map[key].value("timestamp", "")))
                            return;
                        map[key] = v;
                    }
                };
                if (path.starts_with(base + "controls.")) {
                    auto key = path.substr(base.size() + 9);
                    check(safeKey(key));
                    if (!v.is_null()) {
                        if (meta)
                            definition(v);
                        else
                            controlValue(v);
                    }
                    put(meta ? state.definitions : state.values, key, false);
                } else if (!meta && path.starts_with(base + "targets.")) {
                    auto key = path.substr(base.size() + 8);
                    check(safeKey(key));
                    if (v.is_null()) {
                        auto old = state.targetTimes.find(key);
                        if (!validClock || (time > 0 && old != state.targetTimes.end() && old->second.utcMs &&
                                            time < *old->second.utcMs)) continue;
                        put(state.targets, key, true);
                        state.targetTimes.erase(key);
                        continue;
                    }
                    targetValue(v);
                    const auto stamp = v.contains("timestamp") ? timestamp(v.value("timestamp", "")) : time;
                    if (!state.source.replay && stamp > wall + clockTolerance.count()) continue;
                    auto old = state.targetTimes.find(key);
                    if (stamp > 0 && old != state.targetTimes.end() && old->second.utcMs) {
                        if (stamp < *old->second.utcMs) continue;
                        if (stamp == *old->second.utcMs) {
                            // A provider can correct the status within one clock tick.
                            // Neither a correction nor a duplicate makes the fix newer.
                            if (state.targets.at(key) != v) put(state.targets, key, false);
                            continue;
                        }
                    }
                    put(state.targets, key, false);
                    auto& seen = state.targetTimes[key];
                    // A delete and reuse may land in one worker batch. Give the
                    // next acquisition a fresh lifetime even in that case.
                    static std::atomic_uint64_t incarnation{};
                    if (!seen.incarnation) seen.incarnation = ++incarnation;
                    const auto now = std::chrono::duration_cast<std::chrono::microseconds>(
                        Clock::now().time_since_epoch()).count();
                    auto age = stamp > 0 && !state.source.replay ? std::max<int64_t>(0, wall - stamp) : 0;
                    seen.observedUs = age > now / 1000 ? 0 : now - age * 1000;
                    if (stamp > 0) seen.utcMs = stamp;
                    else seen.utcMs.reset();
                } else if (!meta && path.starts_with(notification)) {
                    fields(v, {"state", "message"}, Json::value_t::string);
                    put(state.alarms, path.substr(notification.size()),
                        v.is_null() || v.value("state", "") == "normal");
                } else if (!meta && validClock && path.starts_with("navigation."))
                    navigation(state.nav, path, v, time, update.value("$source", ""));
            }
        }
    }
    auto offset = [&](const char *key) -> std::optional<double> {
        if (state.values.contains(key)) {
            const auto &item = state.values.at(key);
            if (!item.contains("value") || !item.at("value").is_number()) return {};
            auto value = item.value("value", 9999.);
            if (std::abs(value) <= 500 && item.value("units", "m") == "m") return value;
        }
        return {};
    };
    auto forward = offset("antennaForward"), starboard = offset("antennaStarboard");
    if (forward != state.nav.forward || starboard != state.nav.starboard) ++state.nav.originEpoch;
    state.nav.forward = forward;
    state.nav.starboard = starboard;
}

bool State::rewindReplay(std::int64_t latest, std::int64_t stamp) {
    if (!source.replay || stamp <= 0 || latest <= stamp || latest - stamp < 1000) return false;
    // A range reset starts a new spoke generation. Retire its targets and
    // their ordering watermarks at the same boundary, even at equal range.
    range = 0;
    targets.clear();
    targetTimes.clear();
    return true;
}

std::string State::power() const {
    if (!online || !values.contains("power")) return connection;
    auto &p = values.at("power");
    if (!p.contains("value") || !p.at("value").is_number()) return "Unknown";
    constexpr const char *names[]{"Off", "Standby", "TX", "Warming", "Fault"};
    auto n = p.at("value").get<double>();
    return n >= 0 && n < 5 && n == std::floor(n) ? names[int(n)] : "Unknown";
}
bool State::writable(const std::string &key) const {
    if (!online || demo || source.replay || !authorized || alarms.contains("unreachable") ||
        !definitions.contains(key) || !values.contains(key))
        return false;
    auto &d = definitions.at(key);
    auto &v = values.at(key);
    auto type = d.value("dataType", "");
    if (type != "number" && type != "enum" && type != "sector" && type != "zone") return false;
    if (v.contains("units") && v.at("units") != d.value("units", "")) return false;
    return !d.value("isReadOnly", false) && v.value("allowed", true) && v.contains("value") &&
           v.at("value").is_number();
}
bool allowed(const State &s, const Intent &intent) {
    const auto &key = intent.key;
    const auto &body = intent.body;
    auto canTrack = [&] {
        if (s.nav.fixInvalid || !s.targetsSupported || !s.values.contains("targetTracking")) return false;
        const auto &tracking = s.values.at("targetTracking");
        return tracking.contains("value") && (tracking.at("value") == 0 || tracking.at("value") == 1);
    };
    if (intent.action != Intent::control) {
        if (!s.authorized || s.demo || s.source.replay || !s.online || s.alarms.contains("unreachable") ||
            !s.targetsSupported)
            return false;
        if (intent.action == Intent::cancel) return safeKey(key) && s.targets.contains(key);
        return canTrack() && body.size() == 2 && body.value("distance", -1.) > 0 &&
               body.value("distance", -1.) <= s.range && body.value("bearing", -1.) >= 0 &&
               body.value("bearing", -1.) < 2 * std::numbers::pi;
    }
    if (!body.is_object() || !safeKey(key) || !s.writable(key) || !body.contains("value") ||
        !body.at("value").is_number())
        return false;
    auto &d = s.definitions.at(key);
    auto type = d.value("dataType", "");
    if (type != "enum" && type != "number" && type != "zone" && type != "sector") return false;
    double n = body.at("value");
    if (!std::isfinite(n) || (key == "power" && n != 1 && n != 2)) return false;
    // Loss of navigation must not prevent switching tracking off.
    if (key == "dopplerAutoTrack" && n != 0 && !canTrack()) return false;
    if (type == "zone" && key.starts_with("guardZone") && body.contains("enabled") && body.at("enabled") == true &&
        !s.values.at(key).value("enabled", false) && !canTrack())
        return false;
    if (d.value("hasAuto", false) && (!body.contains("auto") || !body.at("auto").is_boolean())) return false;
    if (body.contains("auto") && (!d.value("hasAuto", false) || !body.at("auto").is_boolean())) return false;
    for (auto &[field, v] : body.items())
        if (field != "value" && field != "auto" &&
            !((type == "zone" || type == "sector") &&
              (field == "enabled" || field == "endValue" || field == "startDistance" || field == "endDistance")))
            return false;
    if (d.contains("validValues") && type != "zone" && type != "sector") {
        auto &choices = d.at("validValues");
        return choices.is_array() && std::find(choices.begin(), choices.end(), n) != choices.end();
    }
    if (type == "enum" || n < d.value("minValue", 1e30) || n > d.value("maxValue", -1e30)) return false;
    if (type == "zone" || type == "sector") {
        if (!body.contains("enabled") || !body.at("enabled").is_boolean() ||
            body.value("endValue", -1e30) < d.at("minValue") || body.value("endValue", 1e30) > d.at("maxValue"))
            return false;
        if (type == "zone" &&
            !(body.value("startDistance", -1.) >= 0 && body.value("endDistance", -1.) > body.at("startDistance") &&
              body.at("endDistance") <= d.value("maxDistance", 0.)))
            return false;
    }
    return true;
}
} // namespace helm::radar
