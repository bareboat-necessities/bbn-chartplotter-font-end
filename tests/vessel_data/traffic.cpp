#include "vessel_data/events/mailbox.hpp"
#include <stdexcept>
#include <iostream>
#include <signalk_mini/signalk_input.hpp>
#include <cmath>
using namespace helm::vessel;
using namespace std::chrono_literals;
using ship_data_model::AisEvent;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) throw std::runtime_error(#x);                                                              \
    } while (false)
void remote() {
    Model model;
    model.connections.push_back({200, true});
    signalk_mini::SignalKInput<double> input(model.store);
    Time clock{Clock::time_point{500s}, Utc::time_point{1798675200s}};
    const int64_t t = ship_data_model::midnight_us(2026, 12, 31);
    CHECK(input.initial(R"({"self":"boat","vessels":{"boat":{"mmsi":"123456789"}}})", micros(clock), t));
    CHECK(input.delta(R"({"context":"vessels.urn:mrn:imo:mmsi:234567890","updates":[{
        "$source":"ais","values":[{"path":"navigation.position","value":{"latitude":42,"longitude":-71}},
        {"path":"navigation.headingTrue","value":0},
        {"path":"navigation.speedOverGround","value":5.14444444444},
        {"path":"navigation.courseOverGroundTrue","value":1.5707963267948966},
        {"path":"name","value":"Buoy tender"}]}]})",
                      micros(clock), t));
    auto box = std::make_unique<Mailbox>();
    box->publish(model, clock);
    CHECK(box->traffic.live.size() == 1);
    CHECK(box->current->health(200)->lastAisUs == micros(clock));
    const auto target = box->traffic.live.at(234567890);
    CHECK(target->remote && target->position && target->position->longitude == -71);
    CHECK(!target->details.highAccuracy && !target->details.raim && target->details.remoteMask);
    CHECK(target->details.speedUs == micros(clock) && target->details.courseUs == micros(clock));
    CHECK(target->speedKn && std::abs(*target->speedKn - 10) < .001);
    CHECK(target->courseDeg && std::abs(*target->courseDeg - 90) < .001);
    CHECK(target->dynamicUs == micros(clock) && target->staticUs == micros(clock));
    clock.monotonic += 1s;
    CHECK(input.delta(R"({"context":"vessels.urn:mrn:imo:mmsi:234567890","updates":[{
        "$source":"ais","values":[{"path":"name","value":"Tender"}]}]})",
                      micros(clock), t + 1000000));
    box->publish(model, clock);
    const auto after = box->traffic.live.at(234567890);
    CHECK(after->staticUs == micros(clock) && after->dynamicUs == target->dynamicUs);
    CHECK(after->details.speedUs == target->details.speedUs);
    CHECK(after->headingDeg == 0 && after->details.headingUs == target->details.headingUs);
    CHECK(after->details.courseUs == target->details.courseUs);
    CHECK(input.delta(R"({"context":"vessels.urn:mrn:imo:mmsi:234567890","updates":[{
        "$source":"ais","timestamp":"2026-12-31T00:00:01Z","values":[
        {"path":"navigation.courseOverGroundTrue","value":0}]}]})", micros(clock), t + 1000000));
    box->publish(model, clock);
    const auto course = box->traffic.live.at(234567890);
    CHECK(course->courseDeg == 0 && course->details.courseUs == micros(clock));
    CHECK(course->headingDeg == 0 && course->details.headingUs == target->details.headingUs);
    CHECK(input.delta(R"({"context":"vessels.urn:mrn:imo:mmsi:234567890","updates":[{
        "$source":"ais","timestamp":"2026-12-31T00:00:00Z","values":[
        {"path":"navigation.courseOverGroundTrue","value":1}]}]})", micros(clock), t + 1000000));
    box->publish(model, clock);
    CHECK(box->traffic.live.at(234567890)->courseDeg == 0);
    clock.monotonic += 181s;
    box->publish(model, clock);
    CHECK(box->traffic.live.at(234567890)->stale);
    CHECK(input.delta(R"({"context":"vessels.urn:mrn:imo:mmsi:234567890","updates":[{
        "$source":"ais","values":[{"path":"name","value":"New name"}]}]})",
                      micros(clock), t + 182000000));
    box->publish(model, clock);
    CHECK(box->traffic.live.at(234567890)->stale);
    auto position = [&](const std::string& source, int second, const std::string& value) {
        clock.monotonic += 100ms;
        auto change = R"({"context":"vessels.urn:mrn:imo:mmsi:234567890","updates":[{"$source":")" + source +
                      R"(","timestamp":"2026-12-31T00:03:0)" + std::to_string(second) +
                      R"(Z","values":[{"path":"navigation.position","value":)" + value + "}]}]}";
        CHECK(input.delta(change, micros(clock), t + 184000000));
        box->publish(model, clock);
        return box->traffic.live.at(234567890);
    };
    auto recovered = position("ais", 3, R"({"latitude":40,"longitude":10})");
    CHECK(!recovered->stale && recovered->trail.size() == 1);
    CHECK(position("ais", 2, R"({"latitude":41,"longitude":10})")->position->latitude == 40);
    CHECK(position("other", 4, "null")->position);
    auto switched = position("other", 4, R"({"latitude":42,"longitude":12})");
    CHECK(switched->trail.size() == 1 && switched->details.positionSource != recovered->details.positionSource);
    CHECK(switched->details.nameSource == recovered->details.nameSource);
    CHECK(position("ais", 4, "null")->position);
    auto withdrawn = position("other", 4, "null");
    CHECK(!withdrawn->position && withdrawn->stale && withdrawn->name == "New name");
}

int main() {
    remote();
    Model model;
    auto clock = Time{Clock::time_point{500s}, Utc::time_point{500s}};
    auto& ais = model.store.model().ais;
    auto& table = ais.targets;
    auto box = std::make_unique<Mailbox>();
    auto feed = [&](int id) {
        auto now = micros(clock);
        auto& t = table.touch(id, now);
        t.latitude_deg.set(48, now);
        t.longitude_deg.set(12, now);
        t.last_position_update_us = now;
        t.speed_over_ground_kn.set(8.5, now);
        t.course_over_ground_deg.set(84.4, now);
        table.notify(AisEvent::Updated, id, now);
    };
    constexpr int base = 220000000;
    for (int i = 0; i < 4096; ++i) {
        feed(base + i);
        if (i == 16 || i == 255 || i == 4095) {
            box->publish(model, clock);
            CHECK(box->traffic.live.size() == size_t(i + 1));
        }
    }
    auto original = box->traffic.live.at(base);
    CHECK(original->speedKn == 8.5 && original->courseDeg == 84.4 && !original->stale);
    for (int i = 0; i < 100; ++i) {
        clock.monotonic += 1s;
        feed(base);
        box->publish(model, clock);
    }
    CHECK(original->trail.size() == 1);
    CHECK(box->traffic.live.at(base)->trail.size() <= 64);
    feed(base + 4096);
    box->publish(model, clock);
    CHECK(box->traffic.live.size() == 4096);
    uint64_t stalled{};
    auto full = box->traffic.since(stalled);
    CHECK(full.reset && full.changes.size() == 4096);
    for (const auto& change : full.changes) CHECK(change.target == box->traffic.live.at(change.mmsi));
    ais.own_vessel.mmsi.set(base, micros(clock));
    clock.monotonic += 2s;
    box->publish(model, clock);
    CHECK(!box->traffic.live.contains(base));
    clock.monotonic += 181s;
    box->publish(model, clock);
    CHECK(box->traffic.live.at(base + 4096)->stale);
    clock.monotonic += 600s;
    box->publish(model, clock);
    CHECK(box->traffic.live.empty());
    uint64_t cursor{};
    auto result = box->traffic.since(cursor);
    CHECK(result.reset && result.changes.empty());
}
