/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "traffic/contact.hpp"
#include "alarms/service.hpp"
#include "app/launch.hpp"
#include <chart_api/chart/coordinates.hpp>
#include <cmath>
#include <stdexcept>
using namespace helm::traffic;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
void contacts() {
    using namespace helm::alarms;
    Service alarms([](bool) { return true; });
    Contacts contacts;
    const uint64_t now = 40000000;
    constexpr int mmsi = 234567890;
    auto ship = std::make_shared<helm::vessel::Target>();
    ship->mmsi = mmsi;
    ship->position = helm::vessel::TrackPoint{0, .001, now};
    ship->details.courseUs = ship->details.speedUs = now;
    ship->headingDeg = 90;
    ship->courseDeg = 270;
    ship->speedKn = 5;
    contacts.receive(fromAis(ship));
    auto radar = [&](std::string channel, uint64_t session) {
        auto r = std::make_shared<Report>();
        r->id = {0, "provider", "scanner", channel, std::to_string(mmsi), session};
        r->position = GeoPoint{.001, 0};
        r->observedUs = r->speedUs = r->courseUs = now;
        r->speedKn = 5;
        r->courseDeg = 270;
        r->state = State::tracking;
        return r;
    };
    auto first = radar("A", 1), second = radar("B", 1);
    first->providerCpaM = 2300;
    first->providerTcpaS = 400;
    contacts.replaceRadar({first}, {second});
    contacts.selected = first->id;
    Motion boat{GeoPoint{0, 0}, 5, 90};
    contacts.evaluate(alarms, boat, now);
    CHECK(contacts.list(Filter::ais, Order::range).size() == 1);
    CHECK(contacts.list(Filter::radar, Order::tcpa).size() == 2);
    CHECK(contacts.list(Filter::all, Order::danger).size() == 3);
    CHECK(contacts.selection() && contacts.selection()->estimate.approach.distance.value() < 1);
    CHECK(contacts.selection()->report->providerCpaM == 2300);
    CHECK(alarms.size() == 6); // close range and future CPA, independent for each source
    // Apply edited limits to the same contacts, without another sensor report.
    helm::alarms::Limits edit;
    edit.values = {.01, .1, .05, 0};
    contacts.limits = edit.encounters();
    contacts.evaluate(alarms, boat, now);
    CHECK(!alarms.size());
    contacts.limits = {};
    contacts.evaluate(alarms, boat, now);
    CHECK(alarms.size() == 6);
    contacts.evaluate(alarms, {}, now + 1);
    CHECK(alarms.size() == 6 && contacts.selection()->risk.uncertain());
    for (auto& e : alarms.list()) CHECK(e.event.status == Status::unavailable);
    contacts.evaluate(alarms, boat, now + 2);
    CHECK(alarms.size() == 6 && !contacts.selection()->risk.uncertain());
    // Motion drops out while both positions remain current and close.
    contacts.evaluate(alarms, {boat.position}, now + 2);
    CHECK(alarms.size() == 6 && contacts.selection()->risk.predictionLost);
    CHECK(!contacts.selection()->risk.rangeLost);
    for (const auto& e : alarms.list()) {
        if (e.event.key.condition == Condition::proximity) {
            CHECK(e.event.status == Status::active);
            CHECK(e.event.message.find("lost") == std::string::npos);
        } else CHECK(e.event.status == Status::unavailable);
    }
    contacts.evaluate(alarms, boat, now + 2);
    auto old = first->id;
    contacts.replaceRadar({radar("A", 2)}, {second});
    CHECK(!contacts.selection() && contacts.tracks.size() == 3 && !contacts.tracks.contains(old));
    contacts.evaluate(alarms, boat, now + 3);
    CHECK(alarms.size() == 8);
    contacts.selected = second->id;
    contacts.resetAis();
    CHECK(contacts.selection() && contacts.tracks.size() == 2);
    contacts.replaceRadar({}, {second});
    CHECK(contacts.selection() && contacts.tracks.size() == 1);
    contacts.evaluate(alarms, boat, now + 31000000);
    CHECK(contacts.selection()->state == State::lost && contacts.selection()->risk.uncertain());
    CHECK(!contacts.selection()->estimate.approach.seconds && !contacts.selection()->vectorAvailable);
    contacts.evaluate(alarms, boat, now + 181000000);
    CHECK(contacts.selection()->state == State::expired);
    contacts.replaceRadar({});
    contacts.evaluate(alarms, boat, now + 182000000);
    CHECK(!contacts.selection() && alarms.size() == 8);
    for (auto& e : alarms.list()) CHECK(e.event.status == Status::unavailable);
    contacts.evaluate(alarms, boat, now + 800000000);
    CHECK(!alarms.size());
    auto relative = radar("C", 10);
    relative->position.reset();
    relative->state = State::unregistered;
    relative->rangeM = 1;
    contacts.replaceRadar({relative});
    contacts.evaluate(alarms, boat, now);
    CHECK(!alarms.size() && !contacts.tracks.at(relative->id).estimate.range);
}

void beacons() {
    using namespace helm::alarms;
    using helm::vessel::Kind;
    Service alarms([](bool) { return true; });
    Contacts contacts;
    auto beacon = [&](int mmsi, Kind kind, std::optional<int> status, std::string text) {
        auto t = std::make_shared<helm::vessel::Target>();
        t->mmsi = mmsi;
        t->details.kind = kind;
        t->details.status = status;
        t->details.safety = text;
        t->position = helm::vessel::TrackPoint{0, .005, 1000};
        contacts.receive(fromAis(t));
    };
    beacon(970123456, Kind::sart, 14, "ASSISTANCE");
    beacon(972123456, Kind::mob, 15, "MOB TEST");
    beacon(974123456, Kind::epirb, {}, "");
    contacts.evaluate(alarms, {GeoPoint{0,0}}, 1001);
    auto list = contacts.list(Filter::all, Order::danger);
    CHECK(alarms.size() == 3 && list.size() == 3);
    CHECK(list[0]->report->beacon == Beacon::active && list[0]->estimate.range);
    CHECK(list[1]->report->beacon == Beacon::uncertain);
    CHECK(list[2]->report->beacon == Beacon::test);
    CHECK(alarms.first()->event.severity == Severity::emergency);
    beacon(974123456, Kind::epirb, {}, "EPIRB ACTIVE");
    contacts.evaluate(alarms, {}, 1002);
    CHECK(alarms.size() == 3 && contacts.tracks.at({974123456}).report->beacon == Beacon::active);
    CHECK(!contacts.tracks.at({974123456}).estimate.range);
    beacon(974123456, Kind::epirb, {}, "EPIRB ACTIVE 8AB");
    CHECK(contacts.tracks.at({974123456}).report->beacon == Beacon::active);
    beacon(974123456, Kind::epirb, 14, "EPIRB CANCEL 8AB");
    CHECK(contacts.tracks.at({974123456}).report->beacon == Beacon::uncertain);
    beacon(972123456, Kind::mob, {}, "SART TEST 123");
    CHECK(contacts.tracks.at({972123456}).report->beacon == Beacon::test);
    beacon(972123456, Kind::mob, {}, "MOB TEST NOT CONFIRMED");
    CHECK(contacts.tracks.at({972123456}).report->beacon == Beacon::uncertain);
    auto report = [&](int status, uint64_t time, std::string text, uint64_t broadcast) {
        auto t = std::make_shared<helm::vessel::Target>();
        t->mmsi = 972123456;
        t->details.kind = Kind::mob;
        t->details.status = status;
        t->details.statusUs = time;
        t->details.safety = std::move(text);
        t->details.safetyUs = broadcast;
        contacts.receive(fromAis(t));
        contacts.evaluate(alarms, {}, 1100);
        return contacts.tracks.at({t->mmsi}).report->beacon;
    };
    CHECK(report(15, 1010, "MOB ACTIVE", 1020) == Beacon::active);
    CHECK(report(15, 1010, "ASSISTANCE", 1030) == Beacon::active);
    CHECK(contacts.tracks.at({972123456}).report->ais->details.safety == "ASSISTANCE");
    for (const auto& e : alarms.list())
        if (e.event.key.source == Identity{972123456}.source()) CHECK(e.event.severity == Severity::emergency);
    CHECK(report(15, 1040, "ASSISTANCE", 1030) == Beacon::test);
}

int main() {
    contacts();
    beacons();
    const std::string_view settings[]{"--close-nm", "0.2", "--cpa-nm", "1", "--tcpa-minutes", "5"};
    auto limits = helm::alarms::Limits{}.effective(helm::parseLaunch(settings).alarmOverrides).encounters();
    CHECK(limits.close == .2 * 1852 && limits.cpa == 1852 && limits.horizon == 300);
    for (auto bad : {"0", "-1", "21", "inf", "nan", "1NM"}) {
        const std::string_view args[]{"--cpa-nm", bad};
        try { (void)helm::parseLaunch(args); CHECK(false); } catch (const std::invalid_argument&) {}
    }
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
    ship.speedAge = 31;
    CHECK(calculate(boat, ship).approach.reason == Reason::motion);
    ship.speedAge = 0;
    ship.positionAge = 31;
    CHECK(calculate(boat, ship).approach.reason == Reason::stale);
    boat.position = GeoPoint{0, 81};
    CHECK(calculate(boat, {GeoPoint{0, 81.01}, 0}).approach.reason == Reason::latitude);
    Risk risk;
    risk.update(headOn, {});
    CHECK(risk.approaching && !risk.nearNow);
    risk.update({}, {});
    CHECK(risk.approaching && risk.uncertain());
    risk.update({90, {}, {Reason::past}}, {});
    CHECK(!risk.approaching && risk.nearNow);
    risk.update({190}, {});
    CHECK(risk.nearNow);
    risk.update({210}, {});
    CHECK(!risk.nearNow);
    risk.update({170}, {});
    CHECK(risk.nearNow);
    risk.update({5000, {}, {Reason::available, 920, 880}}, {});
    CHECK(risk.approaching);
    risk.update({5000, {}, {Reason::available, 980, 920}}, {});
    CHECK(risk.approaching);
    risk.update({5000, {}, {Reason::available, 1020, 920}}, {});
    CHECK(!risk.approaching);
}
