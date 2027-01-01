#include "radar/client.hpp"
#include <cmath>
#include <iostream>
#include <numbers>
using namespace helm::radar;
#define CHECK(expr)                                                                                                \
    do {                                                                                                           \
        if (!(expr)) throw std::runtime_error(#expr);                                                              \
    } while (false)

template <class F> void invalid(F f) {
    try {
        f();
    } catch (const std::exception &) {
        return;
    }
    throw std::runtime_error("Expected rejection");
}

int main() {
    constexpr int64_t wall = 1735689600000;
    Json update{{"timestamp", "2025-01-01T00:00:00Z"}};
    Json clear{{"path", "notifications.radar.A.guard"}, {"value", nullptr}};
    CHECK(notification(update, clear, "A", wall)->clear());
    CHECK(!notification(update, clear, "B", wall));
    CHECK(!notification(update, clear, "A", wall + 30001));
    CHECK(!notification(update, clear, "A", wall - 501));
    CHECK(!notification(Json::object(), clear, "A", wall));
    auto active = clear;
    active["value"] = {{"state", "alarm"}};
    auto fast = notification(update, active, "A", wall - 1000);
    CHECK(fast && !fast->clear() && fast->stamp == wall - 1000);
    CHECK(notification(update, clear, "A", wall)->stamp > fast->stamp);
    clear["value"] = {{"state", "normal"}, {"timestamp", "2024-01-01T00:00:00Z"}};
    CHECK(!notification(update, clear, "A", wall));
    State s;
    auto list = Json::parse(R"({"version":"3.4.0","radars":{"A":{},"B":{"replay":true}}})");
    discover(s, list);
    list["version"] = "4.0.0";
    invalid([&] { discover(s, list); });
    auto caps = Json::parse(R"({"spokesPerRevolution":2048,"maxSpokeLength":1024,"supportedRanges":[500,2000],
        "controls":{"gain":{"dataType":"number","minValue":0,"maxValue":100,"hasAuto":true}},
        "legend":{"pixels":[{"color":"#00000000"},{"color":"#00ff00ff"},{"color":"#ff0000ff","type":"dopplerApproaching"}]}})");
    capabilities(s, caps, {"http://boat/helm", "A"});
    CHECK(s.source.legend[2].kind == EchoKind::approaching);
    caps["spokesPerRevolution"] = 999999u;
    invalid([&] { capabilities(s, caps, {"", "B"}); });
    auto now = Clock::now();
    std::uint64_t seq{};
    std::vector<std::uint8_t> bytes{18, 10, 16, 0, 24, 232, 7, 42, 3, 0, 1, 2, 80, 0};
    auto batch = decode(bytes, s, now, 0, seq);
    CHECK(batch.size() == 1 && batch[0].spoke.bearing == 0 && batch[0].spoke.angle == 0);
    CHECK(batch[0].spoke.rangeMeters == 1000 && !batch[0].spoke.antenna);
    bytes[11] = 9;
    invalid([&] { decode(bytes, s, now, 0, seq); });
    CHECK(seq == 1 && batch[0].spoke.samples.back() == 2);
    bytes.resize(5);
    invalid([&] { decode(bytes, s, now, 0, seq); });
    bytes.resize(frameLimit + 1);
    invalid([&] { decode(bytes, s, now, 0, seq); });
    s.nav = {std::numbers::pi / 2, 0., GeoPosition{}, 10., 0., 100000, 100000, 100000};
    for (unsigned i : {0u, 512u, 1024u, 1536u}) {
        Observation o;
        o.spoke.bearing = i;
        o.spoke.unixMillis = 100000;
        normalize(o, s, now, 100100);
        CHECK(o.spoke.bearing == i && !o.spoke.derivedBearing);
        CHECK(std::abs(o.spoke.antenna->longitude - 0.0000898315284) < 1e-9);
    }
    Observation o;
    o.spoke.unixMillis = 100000;
    normalize(o, s, now, 100100);
    CHECK(o.spoke.bearing == 512 && o.spoke.derivedAntenna && o.spoke.deadline == now + 1900ms);
    for (int ahead : {100, 500, 501}) {
        Observation future;
        future.spoke.unixMillis = 100000;
        normalize(future, s, now, 100000 - ahead);
        if (ahead <= 500) {
            CHECK(future.spoke.bearing == 512 && future.spoke.derivedAntenna);
            CHECK(future.spoke.deadline == now + navLife);
        } else {
            CHECK(!future.spoke.bearing && !future.spoke.antenna);
        }
    }
    auto nav = Json::parse(R"({"updates":[{"timestamp":"1970-01-02T00:01:40Z","values":[
        {"path":"navigation.position","value":{"latitude":12,"longitude":15}},
        {"path":"navigation.headingTrue","value":1.5},{"path":"navigation.courseOverGroundTrue","value":1.2},
        {"path":"navigation.gnss.fixValid","value":true}]}]})");
    State live;
    delta(live, nav, "A", 100000);
    CHECK(!live.nav.gps && !live.nav.heading && !live.nav.course && !live.nav.fixMs);
    State replay;
    replay.source.replay = true;
    delta(replay, nav, "A", 100000);
    CHECK(replay.nav.gps && replay.nav.heading && replay.nav.course);
    {
        auto target = [&](const char* time, Json value) {
            Json item = {{"path", "radars.A.targets.7"}, {"value", value}};
            Json change = {{"timestamp", time}, {"values", Json::array({item})}};
            delta(replay, {{"updates", Json::array({change})}}, "A");
        };
        replay.range = 2000;
        target("1970-01-01T00:01:40Z", {{"status", "tracking"}});
        replay.targetTimes.at("7").observedUs = 1234;
        target("1970-01-01T00:01:40Z", {{"status", "tracking"}});
        CHECK(replay.targetTimes.at("7").observedUs == 1234);
        target("1970-01-01T00:01:40Z", {{"status", "lost"}});
        CHECK(replay.targets.at("7").at("status") == "lost");
        CHECK(replay.targetTimes.at("7").observedUs == 1234);
        CHECK(!live.rewindReplay(100000, 40000));
        CHECK(!replay.rewindReplay(100000, 99900)); // reordered spoke
        CHECK(replay.range == 2000 && replay.targetTimes.at("7").utcMs == 100000);
        CHECK(replay.rewindReplay(100000, 40000));
        CHECK(!replay.range && replay.targets.empty() && replay.targetTimes.empty());
        target("1970-01-01T00:00:40Z", {{"status", "acquiring"}});
        CHECK(replay.targetTimes.at("7").utcMs == 40000);
        target("1970-01-01T00:00:39Z", {{"status", "lost"}});
        target("1970-01-01T00:00:39Z", nullptr);
        CHECK(replay.targets.at("7").at("status") == "acquiring");
        target("1970-01-01T00:00:41Z", nullptr);
        CHECK(replay.targets.empty() && replay.targetTimes.empty());
    }
    nav["updates"][0]["timestamp"] = "1970-01-01T00:01:40.500Z";
    delta(live, nav, "A", 100000);
    CHECK(live.nav.gps && live.nav.heading && live.nav.course && live.nav.fixMs == 100500);
    {
        State delayed = s;
        delayed.nav = {};
        delayed.values["antennaForward"] = delayed.values["antennaStarboard"] = Json{{"value", 0.}};
        for (int i : {0, 1}) {
            nav["updates"][0]["timestamp"] = i ? "1970-01-01T00:01:41Z" : "1970-01-01T00:01:40Z";
            auto& values = nav["updates"][0]["values"];
            values[0]["value"]["latitude"] = i ? 42.2 : 42.0;
            values[1]["value"] = (i ? 1. : 359.) * std::numbers::pi / 180;
            delta(delayed, nav, "A", 101000);
        }
        Observation mid;
        mid.spoke.unixMillis = 100500;
        normalize(mid, delayed, now, 101100);
        CHECK(mid.spoke.bearing == 0 && mid.spoke.antenna);
        CHECK(std::abs(mid.spoke.antenna->latitude - 42.1) < .00001);
        mid.spoke.bearing = 123;
        normalize(mid, delayed, now, 101100);
        CHECK(mid.spoke.bearing == 123);
    }
    auto original = o.spoke.antenna;
    o.spoke.derivedAntenna = false;
    normalize(o, s, now, 100100);
    CHECK(!o.spoke.derivedAntenna && o.spoke.antenna == original);
    o = {};
    o.spoke.unixMillis = 100000;
    normalize(o, s, now, 102001);
    CHECK(!o.spoke.bearing && !o.spoke.antenna && o.relativeDeadline > now);
    s.nav.heading.reset();
    normalize(o, s, now, 100200);
    CHECK(!o.spoke.bearing);
    normalize(o, s, now, 105000);
    CHECK(o.relativeDeadline <= now);

    delta(s, Json::parse(R"({"updates":[{"values":[{"path":"radars.A.targets.7","value":{"status":"acquiring"}},
        {"path":"radars.A.controls.gain","value":{"value":50}},{"path":"radars.B.targets.4","value":{}},
        {"path":"notifications.radar.A.guardZone.1","value":{"state":"alarm","message":"Guard"}}]}]})"),
          "A");
    CHECK(s.targets.size() == 1 && s.alarms.size() == 1);
    s.online = true;
    Intent gain{"gain", {{"value", 60}, {"auto", false}}};
    CHECK(!allowed(s, gain));
    s.authorized = true;
    CHECK(allowed(s, gain) && !allowed(s, {"gain", {{"value", 101}, {"auto", false}}}));
    s.values["power"] = {{"value", 2.0}};
    CHECK(s.power() == "TX");
    s.definitions["guardZone1"] =
        Json::parse(R"({"dataType":"zone","minValue":-3.15,"maxValue":3.15,"maxDistance":1000})");
    s.values["guardZone1"] = {{"value", 0}};
    Intent zone{"guardZone1",
                {{"value", 0}, {"endValue", 0.5}, {"startDistance", 100}, {"endDistance", 500}, {"enabled", true}}};
    CHECK(!allowed(s, zone));
    s.targetsSupported = true;
    s.values["targetTracking"] = {{"value", 0}};
    CHECK(allowed(s, zone));
    zone.body["endDistance"] = 90;
    CHECK(!allowed(s, zone));
    s.targetsSupported = false;
    s.range = 1000;
    CHECK(!allowed(s, {"7", {}, Intent::cancel}));
    s.targetsSupported = true;
    CHECK(allowed(s, {"7", {}, Intent::cancel}));
    CHECK(allowed(s, {"", {{"bearing", 0}, {"distance", 500}}, Intent::acquire}));
    CHECK(!allowed(s, {"", {{"bearing", 0}, {"distance", 1001}}, Intent::acquire}));
    s.values["targetTracking"] = {{"value", 3}};
    CHECK(!allowed(s, {"", {{"bearing", 0}, {"distance", 500}}, Intent::acquire}));
    CHECK(allowed(s, {"7", {}, Intent::cancel}));
    zone.body["endDistance"] = 500;
    CHECK(!allowed(s, zone));
    zone.body["enabled"] = false;
    CHECK(allowed(s, zone));
    for (auto status : {"tracking", "lost"}) {
        auto update = Json::parse(
            R"({"updates":[{"values":[{"path":"radars.A.targets.7","value":{"status":"tracking"}}]}]})");
        update["updates"][0]["values"][0]["value"]["status"] = status;
        delta(s, update, "A");
        CHECK(s.targets.at("7").at("status") == status);
    }
    s.source.replay = true;
    CHECK(!allowed(s, gain));
    s.source.replay = false;
    delta(s, Json::parse(R"({"updates":[{"meta":[{"path":"radars.A.controls.gain","value":{"isReadOnly":true}}],
        "values":[{"path":"radars.A.targets.7","value":null},{"path":"notifications.radar.A.guardZone.1","value":null}]}]})"),
          "A");
    CHECK(s.targets.empty() && s.alarms.empty() && !allowed(s, gain));
    std::cout << "Radar protocol and registration passed\n";
}
