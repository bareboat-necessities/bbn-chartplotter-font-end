#include "traffic/encounter.hpp"
#include <chart_api/chart/coordinates.hpp>
#include <cmath>
#include <stdexcept>
using namespace helm::traffic;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
int main() {
    for (double y : {0., 100.}) {
        auto a = closest({1000, y}, {-5, 0});
        CHECK(a.distance == y && a.seconds == 200);
    }
    CHECK(closest({500, 500}, {-5, -5}).seconds == 100);
    CHECK(closest({1000, 0}, {5, 0}).reason == Reason::past);
    CHECK(closest({1000, 0}, {.05, 0}).reason == Reason::parallel);
    CHECK(closest({1000, 0}, {-.2, 0}).reason == Reason::horizon);
    const GeoPoint origin{179.999, 0};
    const double knots = 5. * 3600 / 1852;
    Motion boat{origin, knots, 90};
    Motion ship{::chart::geodesicDirect(origin, 90, 1000), knots, 270};
    CHECK(ship.position->longitude < 0);
    auto headOn = calculate(boat, ship);
    CHECK(std::abs(headOn.approach.seconds.value() - 100) < .01);
    ship.positionAge = 10;
    CHECK(std::abs(calculate(boat, ship).approach.seconds.value() - 95) < .01);
    ship.positionAge = 0;
    ship.courseTrue = 90;
    CHECK(calculate(boat, ship).approach.reason == Reason::parallel);
    ship.knots = knots / 2;
    CHECK(std::abs(calculate(boat, ship).approach.seconds.value() - 400) < .01);
    ship.courseTrue.reset();
    CHECK(calculate(boat, ship).approach.reason == Reason::motion);
    ship.knots = 0;
    CHECK(std::abs(calculate(boat, ship).approach.seconds.value() - 200) < .01);
    ship.positionAge = 31;
    CHECK(calculate(boat, ship).approach.reason == Reason::stale);
    boat.position = GeoPoint{0, 81};
    CHECK(calculate(boat, {GeoPoint{0, 81.01}, 0}).approach.reason == Reason::latitude);
    Risk risk;
    risk.update(headOn, {});
    CHECK(risk.approaching && !risk.nearNow);
    risk.update({}, {});
    CHECK(risk.approaching && risk.uncertain);
    risk.update({90, {}, {Reason::past}}, {});
    CHECK(!risk.approaching && risk.nearNow);
    risk.update({190}, {});
    CHECK(risk.nearNow);
    risk.update({210}, {});
    CHECK(!risk.nearNow);
}
