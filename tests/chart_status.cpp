/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// What the status strip claims about the chart, without a renderer.
#include "chart/status.hpp"

#include <cstdio>
#include <stdexcept>

using namespace helm::charts;
using Reason = api::VisibilityReason;

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition))                                                                                    \
            throw std::runtime_error("line " + std::to_string(__LINE__) + " failed: " #condition);           \
    } while (false)

namespace {
api::ChartEntry entry(const char* id, unsigned scale, const char* name = "") {
    api::ChartEntry e;
    e.id = id;
    e.name = name;
    e.nativeScale = scale;
    e.available = e.active = true;
    return e;
}
api::PaintedChart vector(const char* id, unsigned scale, bool soundings = true) {
    return {.id = id, .nativeScale = scale, .soundings = soundings};
}
api::PaintedChart scan(const char* id, unsigned scale, const char* units) {
    return {.id = id, .nativeScale = scale, .rasterDepthUnits = units};
}
// One ENC under the center at its own scale.
Scene harbour(double displayed = 20000) {
    Scene s;
    s.stack = {entry("US5BOS", 20000, "Boston Inner Harbor")};
    s.painted = {vector("US5BOS", 20000)};
    s.nautical = {true, true, Reason::visible};
    s.displayed = displayed;
    s.attached = true;
    return s;
}

void overzoom() {
    Watch watch;
    auto at = [&](double factor) {
        watch.update(harbour(20000 / factor));
        return watch.status().zoom;
    };
    CHECK(at(1) == ZoomLevel::normal && watch.status().native == 20000);
    // The engine marks anything beyond 1x as overzoom. That is no warning.
    CHECK(at(1.9) == ZoomLevel::normal);
    CHECK(at(2.1) == ZoomLevel::enlarged && std::abs(watch.status().factor - 2.1) < 1e-9);
    CHECK(at(4) == ZoomLevel::warning);
    CHECK(at(9.99) == ZoomLevel::warning);
    CHECK(at(10) == ZoomLevel::extreme);
    // It stays on while a hand trembles at the threshold.
    CHECK(at(9.8) == ZoomLevel::extreme);
    CHECK(at(9.6) == ZoomLevel::warning);
    CHECK(at(3.9) == ZoomLevel::warning);
    CHECK(at(3.8) == ZoomLevel::enlarged);
    CHECK(at(1.95) == ZoomLevel::enlarged);
    CHECK(at(1.9) == ZoomLevel::normal);

    // Another chart does not inherit the level of the last one.
    CHECK(at(9.8) == ZoomLevel::warning && at(10) == ZoomLevel::extreme);
    auto other = harbour(20000 / 9.8);
    other.stack = {entry("US5NYC", 20000)};
    other.painted = {vector("US5NYC", 20000)};
    watch.update(other);
    CHECK(watch.status().zoom == ZoomLevel::warning && watch.status().name == "US5NYC");

    // No warning can outlive its chart.
    at(12);
    auto empty = harbour(1000);
    empty.stack.clear();
    empty.painted.clear();
    empty.nautical = {true, false, Reason::noCoverage};
    watch.update(empty);
    CHECK(watch.status().zoom == ZoomLevel::normal && watch.status().name.empty() && !watch.status().native);

    // But it holds while the tiles of the same chart are being replaced.
    at(12);
    auto replacing = harbour(20000 / 12.);
    replacing.painted.clear();
    replacing.pending = {"US5BOS"};
    watch.update(replacing);
    CHECK(watch.status().zoom == ZoomLevel::extreme && watch.status().native == 20000);
}

void center() {
    Watch watch;
    auto s = harbour();
    s.stack = {entry("US3COAST", 180000), entry("US5BOS", 20000)};
    // A finer chart at the edge of the view is painted last. It is not at the center.
    s.painted = {vector("US3COAST", 180000), vector("US5BOS", 20000), vector("US6PIER", 5000)};
    watch.update(s);
    CHECK(watch.status().id == "US5BOS" && !watch.status().approximate);
    // A scan over a vector chart does not take its place. Alone it does.
    s.stack.push_back(entry("brasil:1501", 50000));
    s.painted.push_back(scan("brasil:1501", 50000, "METROS"));
    watch.update(s);
    CHECK(watch.status().id == "US5BOS");
    s.painted = {scan("brasil:1501", 50000, "METROS")};
    watch.update(s);
    CHECK(watch.status().id == "brasil:1501" && watch.status().approximate && watch.status().name == "1501");
    // The stack knows a scale that the painted page does not.
    s.painted = {vector("US5BOS", 0)};
    watch.update(s);
    CHECK(watch.status().native == 20000 && watch.status().approximate);
}

void units() {
    Watch watch;
    auto label = [&](Scene s) {
        watch.update(s);
        return std::string(watch.status().units);
    };
    auto s = harbour();
    CHECK(label(s) == "METERS");
    s.unit = SoundingUnit::feet;
    CHECK(label(s) == "FEET");
    s.unit = SoundingUnit::fathoms;
    CHECK(label(s) == "FATHOMS");
    // The neighbour is not at the center, but its numbers are on the screen.
    s.painted.push_back(scan("peru:210", 50000, "METROS"));
    CHECK(label(s) == "MIXED UNITS");
    s.painted.back().rasterDepthUnits = "";
    CHECK(label(s) == "UNITS UNKNOWN");
    s.painted = {scan("peru:210", 50000, "BRAZAS")};
    CHECK(label(s) == "FATHOMS");
    // A vector chart without numbers does not clash with a printed unit.
    s.unit = SoundingUnit::metres;
    s.painted.push_back(vector("US5BOS", 20000, false));
    CHECK(label(s) == "FATHOMS");
    s.painted = {vector("US5BOS", 20000, false)};
    CHECK(label(s) == "METERS");
    s.painted.clear();
    CHECK(label(s).empty());
}

void coverage() {
    Watch watch;
    auto with = [&](bool requested, bool effective, Reason reason) {
        Scene s;
        s.attached = true;
        s.nautical = {requested, effective, reason};
        watch.update(s);
        return watch.status().coverage;
    };
    CHECK(Watch{}.status().coverage == Coverage::unknown);
    CHECK(with(true, true, Reason::visible) == Coverage::detailed);
    CHECK(with(true, false, Reason::noCoverage) == Coverage::basemap);
    CHECK(with(true, false, Reason::noData) == Coverage::basemap);
    CHECK(with(true, false, Reason::loading) == Coverage::loading);
    CHECK(with(true, false, Reason::failed) == Coverage::failed);
    CHECK(with(true, false, Reason::resourceLimited) == Coverage::limited);
    CHECK(with(false, false, Reason::disabled) == Coverage::hidden);
    Scene detached = harbour();
    detached.attached = false;
    watch.update(detached);
    CHECK(watch.status().coverage == Coverage::unknown && watch.status().units.empty());
    Scene world = harbour();
    world.world = true;
    world.nautical = {true, false, Reason::noCoverage};
    watch.update(world);
    CHECK(watch.status().coverage == Coverage::basemap && watch.status().world && watch.status().name.empty());
}

void failures() {
    Watch watch;
    watch.failed("US5BOS", "Bad checksum");
    watch.update(harbour());
    CHECK(watch.status().coverage == Coverage::failed && watch.status().failure == "US5BOS · Bad checksum");
    // The same failure says nothing about the chart of another harbour.
    auto away = harbour();
    away.stack = {entry("US5NYC", 20000)};
    away.painted = {vector("US5NYC", 20000)};
    watch.update(away);
    CHECK(watch.status().coverage == Coverage::detailed && watch.status().failure.empty());
    // But it explains an empty screen.
    away.nautical = {true, false, Reason::noCoverage};
    watch.update(away);
    CHECK(watch.status().coverage == Coverage::failed);
    watch.ready("US5BOS");
    CHECK(watch.update(harbour()) && watch.status().coverage == Coverage::detailed);
    watch.failed("", "Disk read error");
    watch.update(harbour());
    CHECK(watch.status().coverage == Coverage::failed && watch.status().failure == "Disk read error");
    watch.restarted();
    watch.update(harbour());
    CHECK(watch.status().coverage == Coverage::detailed);
    CHECK(!watch.update(harbour())); // Nothing new, nothing to redraw.
}

void text() {
    CHECK(shortName("US5NY1CM") == "US5NY1CM" && shortName("brasil:1501") == "1501");
    CHECK(shortName("file:/media/usb/US5NY1CM.000") == "US5NY1CM");
    CHECK(shortName("C:\\charts\\13272.kap") == "13272");
    CHECK(scaleText(20000) == "1:20 000" && scaleText(1234567) == "1:1 230 000" && scaleText(987) == "1:987");
    CHECK(scaleText(999.9) == "1:1 000" && scaleText(0).empty() && scaleText(-5).empty());
}
} // namespace

int main() try {
    overzoom();
    center();
    units();
    coverage();
    failures();
    text();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
