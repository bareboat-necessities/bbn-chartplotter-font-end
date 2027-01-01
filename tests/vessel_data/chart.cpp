#include <cstdio>
#include "chart/vessel.hpp"
#include "chart/traffic.hpp"
#include "alarms/service.hpp"
#include "vessel_data/core/model.hpp"
#include <chart_api/chart/engine.hpp>
#include <signalk_mini/nmea0183_input.hpp>
#include <cmath>
#include <stdexcept>

using namespace helm::vessel;
using namespace std::chrono;
using chart_api::chart::FixQuality;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) throw std::runtime_error(#x);                                                              \
    } while (false)

std::string checksum(std::string body) {
    unsigned check = 0;
    for (unsigned char c : body)
        check ^= c;
    char suffix[4];
    std::snprintf(suffix, sizeof(suffix), "*%02X", check);
    return "$" + body + suffix;
}

int main() {
    auto engine = chart_api::chart::Engine::create().value();
    engine->start().value();
    auto& nav = engine->navigation();
    nav.setFreshness(lifetime).value();
    auto model = std::make_unique<Model>();
    signalk_mini::Nmea0183Input<double> input(model->store);
    auto time = Time::now();
    auto read = [&](std::string body) {
        CHECK(input.feed_line(checksum(body).c_str(), 11, micros(time)));
        return helm::gpsd::adapt(model->snapshot(time), time.monotonic);
    };
    auto report = read("GPRMC,123519,A,4800.000,N,01131.000,E,8.5,084.4,311226,003.1,W");
    auto& fix = report.fix;
    CHECK(fix.position && fix.position->latitude == 48 && fix.fix == FixQuality::standard);
    CHECK(fix.timestamp == sys_days{2026y / December / 31} + 12h + 35min + 19s);
    CHECK(!fix.headingTrue && fix.speedOverGroundKnots == 8.5);
    CHECK(std::abs(fix.courseOverGroundTrue.value() - 84.4) < .001);
    // The engine compares UTC against the real host clock. Rebase only after
    // checking fixture UTC so this test is independent of the calendar date.
    fix.timestamp = Utc::now();
    nav.update(fix).value();
    CHECK(!nav.snapshot().stale && nav.snapshot().state.position == fix.position);
    time.monotonic += 1s;
    auto loss = read("GPRMC,123521,V,,,,,,,311226,,,N");
    CHECK(!loss.fix.position && !loss.fix.speedOverGroundKnots);
    nav.clearFix().value();
    CHECK(!nav.snapshot().state.position && nav.snapshot().lastKnown == fix.position);
    time.monotonic += 1s;
    auto recovery = read("GPRMC,123522,A,4900.000,N,01131.000,E,8.5,084.4,311226,003.1,W");
    CHECK(recovery.fix.position && recovery.fix.position->latitude == 49);
    recovery.fix.timestamp = Utc::now();
    nav.update(recovery.fix).value();
    CHECK(!nav.snapshot().stale);
    time.monotonic += lifetime;
    CHECK(!helm::gpsd::adapt(model->snapshot(time), time.monotonic).fix.position);
    recovery.fix.sourceAge = lifetime + 1ms;
    nav.update(recovery.fix).value();
    CHECK(nav.snapshot().stale);
    // Begin a separate receiver session. The earlier deliberately stale fix
    // may share the same host millisecond as this fixture.
    nav.clearFix().value();
    model->selection.set_freshness(Q::FixQuality, 1500000);
    CHECK(read("GPGGA,123523,4800.000,N,01131.000,E,4,08,0.9,30,M,0,M,,").fix.fix == FixQuality::enhanced);
    time.monotonic += 1s;
    auto enhanced = read("GPRMC,123524,A,4800.000,N,01131.000,E,5,84,311226,,,A");
    CHECK(enhanced.fix.fix == FixQuality::enhanced);
    time.monotonic += 1s;
    auto standard = helm::gpsd::adapt(model->snapshot(time), time.monotonic);
    CHECK(standard.fix.fix == FixQuality::standard && standard.fix.timestamp == enhanced.fix.timestamp);
    CHECK(standard.fix.sourceAge == 1s);
    standard.fix.timestamp = Utc::now();
    nav.update(standard.fix).value();
    CHECK(nav.snapshot().state.fix == FixQuality::standard && !nav.snapshot().stale);
    helm::TrafficLayer layer;
    auto& graphics = engine->overlays();
    auto first = std::make_shared<Target>();
    first->mmsi = 234567890;
    first->position = TrackPoint{48, 11, 100};
    first->headingDeg = 0;
    first->details.headingUs = 100;
    first->courseDeg = 84;
    first->details.courseUs = 100;
    helm::alarms::Service service([](bool) { return true; });
    auto evaluate = [&](uint64_t tick) {
        layer.contacts.evaluate(service, {}, tick);
        CHECK(layer.sync(graphics));
    };
    layer.ingest({false, {{first->mmsi, first}}});
    evaluate(100);
    auto key = layer.symbol(first->mmsi).value();
    CHECK(layer.mmsi(key) == first->mmsi);
    auto next = std::make_shared<Target>(*first);
    next->position = TrackPoint{49, 12, 30000100};
    next->courseDeg = 186;
    next->details.courseUs = 30000100;
    layer.ingest({false, {{next->mmsi, next}}});
    evaluate(30000100);
    auto readSymbol = [&] { return graphics.snapshot(key).value(); };
    using namespace chart_api::chart;
    CHECK(std::get<OverlaySymbol>(readSymbol().geometry).bearingDegrees == 0);
    CHECK(!readSymbol().style.fill);
    evaluate(30000101); // No new report. Only COG is still current.
    auto mark = std::get<chart_api::chart::OverlaySymbol>(graphics.snapshot(key).value().geometry);
    CHECK(mark.position.latitude == 49 && mark.position.longitude == 12 && mark.bearingDegrees == 186);
    CHECK(readSymbol().style.fill);
    evaluate(60000100);
    CHECK(std::get<OverlaySymbol>(readSymbol().geometry).bearingDegrees == 186);
    evaluate(60000101);
    CHECK(std::holds_alternative<OverlayPoint>(readSymbol().geometry));
    evaluate(30000100);
    CHECK(std::get<OverlaySymbol>(readSymbol().geometry).bearingDegrees == 0);
    auto headingOnly = std::make_shared<Target>(*next);
    headingOnly->speedKn = 4;
    headingOnly->details.speedUs = 60000101;
    headingOnly->details.headingUs = 60000101;
    headingOnly->position->timeUs = 60000101;
    layer.ingest({false, {{next->mmsi, headingOnly}}});
    evaluate(60000101);
    auto& track = layer.contacts.tracks.begin()->second;
    CHECK(track.heading == 0 && !track.course && !track.vectorAvailable);
    auto delayed = std::make_shared<Target>(*headingOnly);
    delayed->headingDeg = 120;
    delayed->details.headingUs--;
    layer.ingest({false, {{next->mmsi, delayed}}});
    evaluate(60000102);
    CHECK(track.heading == 0);
    delayed->headingDeg = 360;
    delayed->details.headingUs = 60000103;
    delayed->details.courseUs = 0;
    layer.ingest({false, {{next->mmsi, delayed}}});
    evaluate(60000103);
    CHECK(!track.heading && !track.course);
    CHECK(layer.apply(graphics, {false, {{next->mmsi, {}}}}));
    CHECK(!graphics.snapshot(key) && !layer.mmsi(key));
    CHECK(layer.apply(graphics, {true, {{first->mmsi, first}}}));
    key = layer.symbol(first->mmsi).value();
    CHECK(layer.apply(graphics, {true, {}}));
    CHECK(!graphics.snapshot(key) && layer.contacts.tracks.empty());
    engine->shutdown();
}
