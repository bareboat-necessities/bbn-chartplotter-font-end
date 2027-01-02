#include "radar/display.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
#include <stdexcept>

using namespace helm::radar;
#define CHECK(expr)                                                                                                \
    do {                                                                                                           \
        if (!(expr)) throw std::runtime_error(#expr);                                                              \
    } while (false)

// Drive the same display handoff as the network client, without a window,
// network connection or sleeping for sensor timeouts.
int main(int argc, char **argv) {
    CHECK(argc == 2);
    auto engine = Engine::create().value();
    CHECK(engine->start());
    Display scope;
    for (auto height : {480.f, 640.f}) {
        scope.showControls = true;
        for (auto sheet : {Sheet::main, Sheet::measure, Sheet::tune, Sheet::targets, Sheet::confirm}) {
            scope.sheet = sheet;
            scope.layout({0, 48, 360, height - 88});
            CHECK(!scope.scope.empty() && scope.side.height >= 7 * 48);
            CHECK(scope.scope.bottom() <= scope.side.y || scope.scope.right() <= scope.side.x);
        }
        scope.sheet = Sheet::source;
        scope.layout({0, 48, 360, height - 88});
        CHECK(scope.scope.empty() && scope.chart.empty());
    }
    scope.sheet = Sheet::main;
    scope.showControls = false;
    scope.view = ViewMode::overlay;
    scope.chart = {80, 40, 400, 300};
    State state;
    state.online = true;
    state.range = 1000;
    state.source = {"scanner/A", 1, 2048, 3, false, false, {{}, {EchoKind::intensity, 0, 255, 0, 255}}};
    state.values["antennaForward"] = {{"value", 10}};
    state.values["antennaStarboard"] = {{"value", 0}};
    std::int64_t wall = 100000;
    auto update = [&](std::string path, Json value, std::string ms = "000") {
        Json item = {{"path", path}, {"value", value}};
        Json change = {{"timestamp", "1970-01-01T00:01:40." + ms + "Z"}, {"values", Json::array({item})}};
        delta(state, {{"updates", Json::array({change})}}, "A", wall);
    };
    const auto now = Clock::now();
    std::uint64_t sequence{};
    auto spoke = [&](unsigned slot, bool registered = false) {
        Observation o;
        auto &r = o.spoke;
        r.angle = slot;
        r.rangeMeters = state.range;
        r.unixMillis = wall;
        r.sequence = ++sequence;
        r.samples = {0, 0, 1};
        if (registered) {
            r.bearing = slot;
            r.antenna = GeoPosition{0, 0};
        }
        normalize(o, state, now, wall);
        return o;
    };
    auto present = [&](Returns rows, RadarTime t) {
        Update u{state, {}};
        if (!rows.empty()) u.batches.push_back(std::move(rows));
        scope.consume(*engine, 0, std::move(u), t);
    };
    auto heading = [&] { update("navigation.headingTrue", std::numbers::pi / 2); };
    auto position = [&](std::string ms) { update("navigation.position", {{"latitude", 0}, {"longitude", 0}}, ms); };
    scope.selection = {"provider", "A"};
    Json target = {{"status", "tracking"}, {"position", {{"latitude", 0}, {"longitude", .005},
                   {"distance", 555}, {"bearing", std::numbers::pi / 2}}},
                   {"danger", {{"cpa", 150}, {"tcpa", 60}}}, {"speedOverGround", 1.},
                   {"courseOverGroundTrue", std::numbers::pi}};
    update("radars.A.targets.7", target);
    heading();
    position("000");
    // No display or spokes. Keep the scanner clock under test control.
    {
        auto feed = state;
        feed.targetsSupported = true;
        helm::traffic::Reports reports;
        auto poll = [&](int ms = 0) {
            return monitorTargets(feed, scope.selection, reports, Clock::now(), wall + ms);
        };
        CHECK(poll() == Monitoring::live && reports.size() == 1);
        const auto first = reports.front();
        CHECK(first->position && first->providerCpaM == 150);
        CHECK(poll(2000) == Monitoring::lost && !reports.front()->position);
        CHECK(poll() == Monitoring::live && reports.front()->id == first->id);
        feed.source.replay = true;
        CHECK(poll() == Monitoring::excluded && reports.empty());
        feed.source.replay = false;
        feed.online = false;
        CHECK(poll() == Monitoring::lost && reports.empty());
        feed.online = true;
        feed.targetsSupported = false;
        CHECK(poll() == Monitoring::lost && reports.empty());
        feed.targetsSupported = true;
        auto item = [](Json value) { return Json{{"path", "radars.A.targets.7"}, {"value", value}}; };
        Json batch = {{"timestamp", "1970-01-01T00:01:40.001Z"},
                      {"values", Json::array({item(nullptr), item(target)})}};
        delta(feed, {{"updates", Json::array({batch})}}, "A", wall + 1);
        CHECK(poll(1) == Monitoring::live && reports.front()->id != first->id);
    }
    present({spoke(0)}, now);
    CHECK(scope.north && scope.origin && scope.rows[0].spoke.bearing == 512);
    CHECK(std::abs(scope.origin->longitude - .0000898315284) < 1e-9);
    CHECK(scope.tracks.size() == 1);
    const auto contact = scope.tracks.front();
    CHECK(contact->position && contact->providerCpaM == 150 && contact->providerTcpaS == 60);
    CHECK(contact->providerUtcMs == 100000 && contact->observedUs);
    CHECK(contact->courseDeg == 180 && contact->bearingDeg == 90);
    CHECK(std::abs(*contact->speedKn - 3600. / 1852) < 1e-8);
    CHECK(contact->id.generation == 1 && contact->id.track == "7");
    scope.scope = {0, 0, 300, 300};
    scope.orientation = helm::radar::Orientation::head;
    const auto ahead = scope.point(*contact);
    CHECK(ahead && std::abs(ahead->x - 150) < .01 && ahead->y < 150); // east while heading east
    scope.orientation = helm::radar::Orientation::north;
    const auto east = scope.point(*contact);
    CHECK(east && east->x > 150 && std::abs(east->y - 150) < .01);
    // A late delta cannot replace newer provider data.
    update("radars.A.targets.7", target, "020");
    update("radars.A.targets.7", {{"status", "lost"}}, "010");
    CHECK(state.targets["7"]["status"] == "tracking");
#ifndef CHART_API_CHART_CAMERA_ONLY
    auto status = [&] { return engine->radar().status(state.source.id); };
    CHECK(status().rows == 1);
    CHECK(scope.chartOrigin(now, true) == scope.origin);
    CHECK(!scope.chartOrigin(now + navLife, true));
    // Split must never fall back to the primary PPI's valid antenna.
    scope.view = ViewMode::split;
    scope.splitChannel = "B";
    scope.secondary = std::make_unique<Display>();
    auto& other = *scope.secondary;
    other.view = ViewMode::overlay;
    other.chart = scope.chart;
    CHECK(!scope.chartOrigin(now, true));
    auto second = state;
    second.source.id = "scanner/B";
    auto publish = [&] {
        auto row = spoke(0, true);
        row.spoke.antenna = GeoPosition{42, -71};
        other.consume(*engine, 0, Update{second, {{row}}}, now);
    };
    publish();
    CHECK(scope.chartOrigin(now, true) && scope.chartOrigin(now, true)->latitude == 42);
    other.selection.id = "B";
    other.data.radars["B"] = {{"brand", "Emulator"}};
    CHECK(!scope.chartOrigin(now, true) && scope.chartOrigin(now, false));
    second.values["power"] = {{"value", 1}};
    publish();
    CHECK(!scope.chartOrigin(now, true));
    second.values["power"] = {{"value", 2}};
    ++second.source.generation;
    other.consume(*engine, 0, Update{second, {}}, now);
    CHECK(!scope.chartOrigin(now, true));
    publish();
    CHECK(scope.chartOrigin(now, true));
    other.clear(*engine);
    scope.secondary.reset();
    scope.view = ViewMode::overlay;
#endif
    // A positive quality report doesn't supersede a delayed position withdrawal.
    wall = 100200;
    const auto epoch = state.nav.originEpoch;
    update("navigation.gnss.fixValid", true, "100");
    update("navigation.position", nullptr, "050");
    CHECK(!state.nav.gps && state.nav.originEpoch == epoch + 1 && state.nav.positionMs == 100050);
    present({}, now);
    CHECK(!scope.chartOrigin(now, true));
    CHECK(!scope.origin && !scope.rows[0].spoke.antenna && scope.north && scope.relative);
    CHECK(!scope.tracks.front()->position && scope.tracks.front()->rangeM == 555);
    CHECK(scope.tracks.front()->state == helm::traffic::State::unregistered);
    CHECK(scope.point(*scope.tracks.front())); // north is enough for the scope without a GNSS fix
    CHECK(contact->position); // immutable prior report
    update("radars.A.targets.7", nullptr, "060");
    present({}, now);
    CHECK(scope.tracks.empty() && state.targetTimes.empty());
#ifndef CHART_API_CHART_CAMERA_ONLY
    CHECK(!status().active);
#endif
    // Reject pre-recovery data and stale quality reports. Repeated positive
    // reports must still allow samples captured since recovery.
    update("navigation.gnss.fixValid", false, "120");
    update("navigation.gnss.fixValid", true, "150");
    update("navigation.gnss.fixValid", true, "200");
    update("navigation.gnss.fixValid", false, "180");
    CHECK(!state.nav.fixInvalid && state.nav.fixMs == 100200);
    position("140");
    update("navigation.courseOverGroundTrue", 1.0, "140");
    CHECK(!state.nav.gps && !state.nav.course);
    position("175");
    update("navigation.courseOverGroundTrue", 1.0, "175");
    CHECK(state.nav.gps && state.nav.course);
    present({}, now);
    CHECK(!scope.origin);
    present({spoke(1)}, now);
    CHECK(scope.origin);
    // Withdrawal and recovery can both be in the same UI poll, even with
    // pre-loss spokes still in the mailbox.
    update("radars.A.targets.7", target, "200");
    auto queued = spoke(2);
    update("navigation.headingTrue", nullptr);
    heading();
    present({queued}, now);
    CHECK(!scope.north && !scope.origin && scope.relative && !scope.rows[1].spoke.bearing);
    CHECK(scope.tracks.size() == 1 && scope.tracks.front()->bearingDeg == 90);
    CHECK(!scope.point(*scope.tracks.front())); // no plot or pick while bow-relative
    scope.orientation = helm::radar::Orientation::head;
    CHECK(!scope.point(*scope.tracks.front()));
    present({spoke(3), spoke(4, true)}, now);
    CHECK(scope.north && scope.origin && scope.rows[3].spoke.derivedAntenna);
    CHECK(scope.point(*scope.tracks.front()));
    update("radars.A.controls.antennaForward", {{"value", 20}});
    present({}, now);
    CHECK(!scope.rows[3].spoke.antenna && scope.rows[3].spoke.bearing);
    update("navigation.headingTrue", nullptr);
    present({}, now);
    CHECK(scope.north && scope.origin && scope.rows[4].spoke.bearing == 4);
#ifndef CHART_API_CHART_CAMERA_ONLY
    CHECK(status().rows == 1);
#endif
    // Actual SignalK Mini stream deltas from synthetic HDT, RMC and
    // no-fix GSA input. The last update has no position withdrawal.
    scope.clear(*engine);
    std::ifstream trace(argv[1]);
    Json hdt, rmc, gsa;
    CHECK(trace >> hdt >> rmc >> gsa);
    wall = 1798672464000; // UTC clock at capture, independent of the test runner's clock
    delta(state, hdt, "A", wall);
    delta(state, rmc, "A", wall);
    CHECK(state.nav.gps && state.nav.course && state.nav.heading);
    CHECK(std::abs(state.nav.gps->latitude - 48.1173) < 1e-7);
    CHECK(std::abs(*state.nav.course - 1.47305787) < 1e-7);
    CHECK(state.nav.positionMs == wall && state.nav.headingMs == wall);
    present({spoke(5)}, now + 1s);
    CHECK(scope.origin && scope.north && scope.rows[5].spoke.bearing == 517);
#ifndef CHART_API_CHART_CAMERA_ONLY
    CHECK(status().rows == 1);
#endif
    auto pending = spoke(6);
    delta(state, gsa, "A", wall);
    CHECK(state.nav.fixInvalid && !state.nav.gps && !state.nav.course);
    state.values["targetTracking"] = {{"value", 0}};
    state.authorized = state.targetsSupported = true;
    Intent acquire{"", {{"bearing", 0.5}, {"distance", 500}}, Intent::acquire};
    CHECK(!allowed(state, acquire));
    present({pending}, now + 1s);
    CHECK(scope.north && scope.relative && !scope.origin);
#ifndef CHART_API_CHART_CAMERA_ONLY
    CHECK(!status().active);
#endif
    auto stale = rmc;
    stale["updates"][0]["timestamp"] = "1970-01-01T00:01:40Z";
    delta(state, stale, "A", wall);
    CHECK(state.nav.fixInvalid && !state.nav.gps);
    delta(state, rmc, "A", wall);
    CHECK(!state.nav.fixInvalid && state.nav.gps && allowed(state, acquire));
    present({}, now + 1s);
    CHECK(!scope.origin);
    present({spoke(7)}, now + 1s);
    CHECK(scope.origin);
#ifndef CHART_API_CHART_CAMERA_ONLY
    CHECK(status().rows == 1);
#endif
    present({}, now + echoLife);
    CHECK(!scope.relative && !scope.north && !scope.origin);
#ifndef CHART_API_CHART_CAMERA_ONLY
    CHECK(!status().active);
#endif
    scope.clear(*engine);
    engine->shutdown();
    std::cout << "Navigation withdrawal and recovery passed\n";
}
