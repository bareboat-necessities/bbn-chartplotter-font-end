#include "vessel_data/events/mailbox.hpp"
#include <stdexcept>
#include <iostream>
using namespace helm::vessel;
using namespace std::chrono_literals;
using ship_data_model::AisEvent;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) throw std::runtime_error(#x);                                                              \
    } while (false)
int main() {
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
