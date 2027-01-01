#include "anchor/watch.hpp"
#include <chart_api/chart/coordinates.hpp>
#include <fstream>
#include <stdexcept>
using namespace helm::anchor;
using namespace std::chrono_literals;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
int main() {
    const auto start = Clock::now();
    auto file = std::filesystem::temp_directory_path() / ("watch-" + std::to_string(start.time_since_epoch().count()));
    Watch watch;
    watch.restore(file);
    Fix gps{{179.9999, 45}, 2, "A"};
    CHECK(!watch.arm({}, 50));
    CHECK(!watch.arm(Fix{gps.point, 50, "A"}, 50));
    CHECK(!watch.arm(Fix{gps.point, -1, "A"}, 50));
    CHECK(!watch.arm(Fix{gps.point, 2, "A", true}, 50));
    CHECK(!watch.arm(gps, 4));
    CHECK(!watch.arm(gps, 50, GeoPoint{0, 91}));
    CHECK(watch.arm(gps, 50));
    CHECK(!watch.arm(gps, 25));
    auto sample = [&](int sec, double m) {
        auto fix = gps;
        fix.point = ::chart::geodesicDirect(gps.point, 90, m);
        watch.sample(fix, start + std::chrono::seconds(sec));
    };
    sample(0, 51);
    CHECK(watch.status() == Status::degraded);
    sample(1, 54);
    sample(4, 49);
    sample(6, 55);
    CHECK(!watch.breached());
    sample(10, 55);
    sample(11, 55);
    CHECK(watch.breached());
    watch.sample({}, start + 12s);
    CHECK(watch.status() == Status::noFix && watch.breached());
    watch.sample(Fix{gps.point, 2, "A", true}, start + 12s);
    CHECK(watch.status() == Status::degraded && watch.breached());
    watch.sample(Fix{gps.point, 1, "B"}, start + 13s);
    CHECK(watch.breached() && watch.status() == Status::referenceLost);
    sample(14, 41);
    CHECK(!watch.breached());
    CHECK(watch.resize(60) && watch.guard()->center == gps.point);
    Watch restarted;
    restarted.restore(file);
    CHECK(restarted.gap() && restarted.guard()->radius == 60);
    restarted.sample(gps, start + 20s);
    CHECK(restarted.gap() && restarted.status() == Status::inside);
    restarted.reviewed();
    CHECK(!restarted.gap());
    restarted.sample(gps, start + 30s);
    CHECK(restarted.gap());
    CHECK(restarted.disarm());
    Watch off;
    off.restore(file);
    CHECK(!off.guard());
    std::filesystem::remove(file);
    // Recovery after a write failure must preserve both the live center and radius.
    CHECK(off.arm(gps, 50, GeoPoint{10, -10}));
    std::filesystem::remove(file);
    std::filesystem::create_directory(file);
    CHECK(!off.resize(55) && off.failed() && off.guard()->radius == 50);
    CHECK(!off.disarm() && off.guard()->center.latitude == -10);
    std::filesystem::remove(file);
    CHECK(off.disarm() && !off.failed());
    std::ofstream(file) << "malformed";
    Watch damaged;
    damaged.restore(file);
    CHECK(damaged.failed() && !damaged.guard());
    std::filesystem::remove(file);
    Watch blocked;
    blocked.restore(file / "anchor.json");
    std::ofstream(file) << "blocked";
    CHECK(!blocked.arm(gps, 20) && blocked.failed() && !blocked.guard());
    std::filesystem::remove(file);
    auto bow = gps;
    bow.point = ::chart::geodesicDirect(gps.point, 0, 3);
    CHECK(!reference(bow, 3, 0, {}));
    auto converted = reference(bow, 3, 0, 0);
    CHECK(converted && ::chart::geodesicInverse(gps.point, converted->point).distanceMetres < .01);
    CHECK(watch.disarm());
    CHECK(watch.arm(converted, 25));
    Fix stern{::chart::geodesicDirect(gps.point, 180, 4), 2, "B"};
    watch.sample(reference(stern, -4, 0, 0), start + 40s);
    CHECK(watch.status() == Status::inside && watch.distance.value() < .01);
    std::filesystem::remove(file);
}
