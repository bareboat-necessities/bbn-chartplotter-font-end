/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "alarms/service.hpp"
#include "traffic/contact.hpp"
#include "chart/traffic.hpp"
#include <chart_api/chart/engine.hpp>
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
#ifdef __linux__
#include <sys/resource.h>
#endif

using namespace helm;
using namespace helm::traffic;
using namespace std::chrono;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)

// AIS occupancy is at the default Mini capacity. One nearby AIS target and
// a radar track with the same printed number must each raise exactly one alarm.
int main() {
    auto engine = chart_api::chart::Engine::create().value();
    engine->start().value();
    TrafficLayer layer;
    auto& contacts = layer.contacts;
    int tones{};
    alarms::Clock::time_point clock{};
    alarms::Service alarms([&](bool play) { tones += play; return true; }, [&] { return clock; });
    vessel::TrafficUpdate frame;
    constexpr int first = 234000000;
    constexpr uint64_t start = 10000000;
    for (int i = 0; i < 4096; ++i) {
        auto t = std::make_shared<vessel::Target>();
        t->mmsi = first + i;
        t->position = vessel::TrackPoint{i ? 48.01 + (i / 64) * .001 : 48., 11.001 + (i % 64) * .001, start};
        t->speedKn = 0;
        t->details.speedUs = start;
        frame.changes.push_back({t->mmsi, t});
    }
    CHECK(layer.apply(engine->overlays(), frame));
    CHECK(contacts.tracks.size() == 4096);
    const auto selected = layer.symbol(first);
    CHECK(selected);
    contacts.selected = layer.identity(*selected);
    std::vector<double> elapsed;
    for (unsigned step = 0; step < 100; ++step) {
        auto begin = steady_clock::now();
        clock += milliseconds(100);
        auto now = start + step * 100000;
        // Update a rotating set of AIS targets and the selected contact.
        vessel::TrafficUpdate update;
        for (unsigned i = 0; i < 32; ++i) {
            auto t = std::make_shared<vessel::Target>(*frame.changes[i ? 32 * step + i : 0].target);
            t->position->longitude += step * .000001;
            t->position->timeUs = t->details.speedUs = now;
            update.changes.push_back({t->mmsi, t});
        }
        layer.ingest(update);
        auto r = std::make_shared<Report>();
        r->id = {0, "provider", "scanner", "A", std::to_string(first), 1};
        r->state = State::tracking;
        r->observedUs = now;
        r->position = GeoPoint{11.001, 48.0001 + step * 1e-6};
        contacts.replaceRadar({r});
        const auto lon = 11. + step * .000001;
        chart_api::chart::NavigationState boat;
        boat.position = chart_api::chart::GeoPosition{48, lon};
        boat.fix = chart_api::chart::FixQuality::standard;
        engine->navigation().update(boat).value();
        engine->actions().panByPixels({step % 2 ? 48. : -48., 0});
        engine->processEvents();
        contacts.evaluate(alarms, {GeoPoint{lon, 48}, 0}, now);
        alarms.tick();
        CHECK(layer.sync(engine->overlays(), 25));
        if (!step) {
            auto read = [&](int i) { return engine->overlays().snapshot(layer.symbol(first + i).value()).value(); };
            CHECK(read(0).policy.safetyCritical && read(0).style.sizePixels >= 20);
            auto ordinary = read(1500);
            CHECK(std::holds_alternative<chart_api::chart::OverlayPoint>(ordinary.geometry));
            CHECK(ordinary.style.sizePixels < 5);
            CHECK(layer.sync(engine->overlays(), 1));
            CHECK(read(1500).style.sizePixels >= 10);
        }
        CHECK(layer.symbol(first) == selected && contacts.selection());
        CHECK(contacts.selection()->report->observedUs == now);
        CHECK(contacts.tracks.size() == 4097 && alarms.size() == 2);
        CHECK(alarms.history().size() == 2 && tones == 1);
        elapsed.push_back(duration<double, std::milli>(steady_clock::now() - begin).count());
    }
    // Force a stalled-reader snapshot without withdrawing either threat.
    frame.reset = true;
    layer.ingest(frame);
    contacts.evaluate(alarms, {GeoPoint{11, 48}, 0}, start + 10000000);
    CHECK(alarms.history().size() == 2 && contacts.selection());
    auto events = alarms.list();
    CHECK(events[0].event.key.source != events[1].event.key.source);
    contacts.replaceRadar({});
    contacts.evaluate(alarms, {GeoPoint{11, 48}, 0}, start + 10000000);
    CHECK(contacts.tracks.size() == 4096);
    CHECK(alarms.size() == 2);
    for (const auto& entry : alarms.list()) {
        bool ais = entry.event.key.source == contacts.selected->source();
        CHECK(entry.event.status == (ais ? alarms::Status::active : alarms::Status::unavailable));
    }
    alarms.report({{alarms::Condition::mob, "helm"}, alarms::Severity::emergency, "Man overboard"});
    contacts.resetReplay(alarms);
    contacts.evaluate(alarms, {}, start);
    CHECK(contacts.tracks.empty() && !contacts.selected);
    CHECK(alarms.size() == 1 && alarms.first()->event.key.condition == alarms::Condition::mob);
    std::sort(elapsed.begin(), elapsed.end());
    std::cout << "4096 AIS + radar, navigation, pan, alarm evaluation (no rendering), median "
              << elapsed[49] << " ms, p95 " << elapsed[94] << " ms";
#ifdef __linux__
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) std::cout << ", peak " << usage.ru_maxrss << " KiB";
#endif
    std::cout << '\n';
    engine->shutdown();
}
