#include "radar/display.hpp"
#include <cmath>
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
int main() {
    auto engine = Engine::create().value();
    CHECK(engine->start());
    Display scope;
    scope.view = ViewMode::overlay;
    scope.chart = {80, 40, 400, 300};
    State state;
    state.online = true;
    state.range = 1000;
    state.source = {"scanner/A", 1, 2048, 3, false, false, {{}, {EchoKind::intensity, 0, 255, 0, 255}}};
    state.values["antennaForward"] = {{"value", 10}};
    state.values["antennaStarboard"] = {{"value", 0}};
    auto update = [&](std::string path, Json value) {
        Json item = {{"path", path}, {"value", value}};
        Json change = {{"timestamp", "1970-01-01T00:01:40Z"}, {"values", Json::array({item})}};
        delta(state, {{"updates", Json::array({change})}}, "A");
    };
    const auto now = Clock::now();
    std::uint64_t sequence{};
    auto spoke = [&](unsigned slot, bool registered = false) {
        Observation o;
        auto &r = o.spoke;
        r.angle = slot;
        r.rangeMeters = state.range;
        r.unixMillis = 100000;
        r.sequence = ++sequence;
        r.samples = {0, 0, 1};
        if (registered) {
            r.bearing = slot;
            r.antenna = GeoPosition{0, 0};
        }
        normalize(o, state, now, 100000);
        return o;
    };
    auto present = [&](Returns rows, RadarTime t) {
        Update u{state, {}};
        if (!rows.empty()) u.batches.push_back(std::move(rows));
        scope.consume(*engine, 0, std::move(u), t);
    };
    auto heading = [&] { update("navigation.headingTrue", std::numbers::pi / 2); };
    auto position = [&] { update("navigation.position", {{"latitude", 0}, {"longitude", 0}}); };
    heading();
    position();
    present({spoke(0)}, now);
    CHECK(scope.north && scope.origin && scope.rows[0].spoke.bearing == 512);
    CHECK(std::abs(scope.origin->longitude - .0000898315284) < 1e-9);
#ifndef CHART_API_CHART_CAMERA_ONLY
    auto status = [&] { return engine->radar().status(state.source.id); };
    CHECK(status().rows == 1);
#endif
    // Removing the GPS fix strips only the derived origin, without a new spoke.
    update("navigation.position", nullptr);
    present({}, now);
    CHECK(!scope.origin && scope.north && scope.relative);
#ifndef CHART_API_CHART_CAMERA_ONLY
    CHECK(!status().active);
#endif
    position();
    present({}, now);
    CHECK(!scope.origin);
    present({spoke(1)}, now);
    CHECK(scope.origin);
    // Withdrawal and recovery can both be in the same UI poll, even with
    // pre-loss spokes still in the mailbox.
    auto queued = spoke(2);
    update("navigation.headingTrue", nullptr);
    heading();
    present({queued}, now);
    CHECK(!scope.north && !scope.origin && scope.relative && !scope.rows[1].spoke.bearing);
    present({spoke(3), spoke(4, true)}, now);
    CHECK(scope.north && scope.origin && scope.rows[3].spoke.derivedAntenna);
    update("radars.A.controls.antennaForward", {{"value", 20}});
    present({}, now);
    CHECK(!scope.rows[3].spoke.antenna && scope.rows[3].spoke.bearing);
    update("navigation.headingTrue", nullptr);
    present({}, now);
    CHECK(scope.north && scope.origin && scope.rows[4].spoke.bearing == 4);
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
