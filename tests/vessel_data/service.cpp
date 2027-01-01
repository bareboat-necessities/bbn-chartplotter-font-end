#include "vessel_data/api/service.hpp"
#include "vessel_data/core/model.hpp"
#include "vessel_data/connections/gpsd/watch.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace helm::vessel;
using namespace std::chrono_literals;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) throw std::runtime_error(#x);                                                              \
    } while (false)

void discovery() {
    std::vector<std::string> attempts;
    bool local = true;
    auto attempt = [&](const std::string& endpoint) {
        attempts.push_back(endpoint);
        return local;
    };
    int searches = 0;
    std::vector<std::string> answers{"server:3000"};
    auto discover = [&] {
        ++searches;
        return answers;
    };
    connectGpsd("", attempt, discover);
    CHECK(!searches && attempts.back() == "127.0.0.1:2947");
    local = false;
    connectGpsd("", attempt, discover);
    CHECK(searches == 1 && attempts.back() == "server:3000");
    answers.push_back("other:3001");
    CHECK(connectGpsd("", attempt, discover) == Status::ambiguous);
    CHECK(attempts.size() == 4);
    connectGpsd("pin:2947", attempt, discover);
    CHECK(attempts.back() == "pin:2947" && searches == 2);
    CHECK(connectGpsd("off", attempt, discover) == Status::disabled);
    CHECK(attempts.size() == 5 && searches == 2);
}

void epochs() {
    auto time = Time{Clock::time_point{30s},
                     Utc::time_point{std::chrono::sys_days{std::chrono::year{2026} / 12 / 30} + 12h}};
    Model model;
    CHECK(model.read(
        R"({"class":"TPV","mode":2,"time":"2026-12-30T11:59:59.500Z","lat":42,"lon":-71,"eph":2.5})", time));
    time.monotonic += 1s;
    time.utc += 1s;
    CHECK(model.read(
        R"({"class":"TPV","mode":2,"time":"2026-12-30T11:59:59.500Z","track":280,"speed":1.852})", time));
    auto view = model.snapshot(time);
    CHECK(view.data[Q::Position].age_us(view.data.now_us) == 1500000);
    CHECK(view.value(Q::CourseTrueDeg) == 280 && view.value(Q::HorizontalAccuracyM) == 2.5);
    time.monotonic += 3500ms;
    time.utc += 3500ms;
    view = model.snapshot(time);
    CHECK(view.status == Status::stale && !view.value(Q::CourseTrueDeg) && !view.value(Q::Position));
    CHECK(model.read(R"({"class":"TPV","mode":3,"lat":41,"lon":-71,"track":360})", time));
    CHECK(model.snapshot(time).value(Q::CourseTrueDeg) == 0);
    CHECK(!model.snapshot(time).value(Q::HorizontalAccuracyM));
}

void devices() {
    const auto now = Time{Clock::time_point{30s}, Utc::time_point{70s}};
    constexpr auto a = R"({"class":"TPV","device":"a","mode":2,"lat":48,"lon":1,"speed":2})";
    constexpr auto b = R"({"class":"TPV","device":"b","mode":3,"lat":49,"lon":2})";
    Model automatic;
    automatic.read(a, now);
    CHECK(automatic.snapshot(now).value(Q::Position) == 48);
    automatic.read(b, now);
    CHECK(automatic.snapshot(now).status == Status::ambiguous);
    CHECK(!automatic.snapshot(now).value(Q::SpeedOverGroundKn));
    Model selected("b");
    CHECK(!selected.read(a, now));
    CHECK(selected.read(b, now));
    auto view = selected.snapshot(now);
    CHECK(view.value(Q::Position) == 49 && view.device == "b");
    CHECK(!view.value(Q::SpeedOverGroundKn));
    auto later = now;
    later.monotonic += 5s;
    view = selected.snapshot(later);
    CHECK(view.status == Status::stale && !view.value(Q::Position));
    CHECK(view.data[Q::Position].value == 49);
}

void headings() {
    using namespace std::chrono;
    // NOAA WMM2025 test vectors, WGS84 ellipsoidal height 0 km, degrees east.
    const auto epoch = sys_days{2025y / January / 1};
    const auto middle = sys_days{2027y / January / 1} + 4380h;
    for (auto [lat, lon, start, later] : {std::array{80., 0., 1.28, 2.59},
                                         std::array{0., 120., -.16, -.24},
                                         std::array{-80., -120., 68.78, 68.49}}) {
        CHECK(std::abs(declination(lat, lon, epoch).value() - start) < .005);
        CHECK(std::abs(declination(lat, lon, middle).value() - later) < .005);
    }
    CHECK(!declination(89, -121, epoch) && !declination(75, -90, epoch));
    CHECK(!declination(0, 120, epoch - 1s) && !declination(0, 120, sys_days{2030y / January / 1}));
    CHECK(!declination(91, 10, epoch) && !declination(0, 200, epoch));
    Snapshot s;
    s.utc = epoch;
    auto& position = s.data.selected[signalk_mini::index_of(Q::Position)];
    auto& compass = s.data.selected[signalk_mini::index_of(Q::HeadingMagneticDeg)];
    auto& course = s.data.selected[signalk_mini::index_of(Q::CourseTrueDeg)];
    position.valid = course.valid = true;
    position.value = 80;
    position.source = 11;
    course.value = 187;
    CHECK(!s.heading().trueDegrees);
    compass.valid = true;
    compass.source = 12;
    compass.value = 359;
    auto east = s.heading();
    CHECK(east.derived && std::abs(*east.trueDegrees - .28) < .005);
    position.utc_us = duration_cast<microseconds>(middle.time_since_epoch()).count();
    CHECK(std::abs(s.heading().trueDegrees.value() - 1.59) < .005);
    position.value = 0;
    position.longitude_deg = 120;
    compass.value = 0;
    CHECK(std::abs(s.heading().trueDegrees.value() - 359.76) < .005);
    position.valid = false;
    CHECK(!s.heading().trueDegrees);
    position.valid = true;
    s.data.now_us = 5000000;
    position.received_us = s.data.now_us;
    CHECK(!s.heading().trueDegrees);
    compass.received_us = s.data.now_us;
    position.received_us = 0;
    CHECK(!s.heading().trueDegrees);
    auto& gyro = s.data.selected[signalk_mini::index_of(Q::HeadingTrueDeg)];
    gyro.valid = true;
    gyro.received_us = s.data.now_us;
    gyro.value = 125;
    CHECK(!s.heading().derived && s.heading().trueDegrees == 125);
    position.received_us = s.data.now_us;
    gyro.source = 206;
    s.preferredHeading = 200;
    CHECK(!s.heading().derived && s.heading().trueDegrees == 125);
    s.preferredHeading = 12;
    CHECK(s.heading().derived && std::abs(s.heading().trueDegrees.value() - 359.76) < .005);
}

void lifecycle() {
    Subscription detached;
    for (int i = 0; i < 12; ++i) {
        Service service;
        service.start({.mode = Mode::demo});
        auto first = service.subscribe(), second = service.subscribe();
        auto view = service.snapshot();
        CHECK(view && view->mode == Mode::demo);
        CHECK(view->value(Q::SpeedOverGroundKn) == 6.4);
        CHECK(view->value(Q::DepthTransducerM) == 8.2);
        CHECK(view->value(Q::ApparentWindKn) == 12.6);
        CHECK(!view->value(Q::HeadingTrueDeg));
        CHECK(first.poll([&](const Update& u) {
            CHECK(u.snapshot->value(Q::CourseTrueDeg) == 38);
            first = {};
        }));
        CHECK(!first.take());
        auto update = second.take();
        CHECK(update && !update->events.empty() && !update->missed);
        service.stop();
        CHECK(!second.take() && !service.snapshot());
        service.start({.endpoint = "off"});
        detached = service.subscribe();
        CHECK(service.snapshot()->status == Status::disabled);
        CHECK(!service.snapshot()->value(Q::Position));
    }
    CHECK(!detached.take());
}

int main(int argc, char** argv) try {
    if (argc == 1) {
        discovery();
        epochs();
        devices();
        headings();
        lifecycle();
        return 0;
    }
    Service service;
    service.start({.endpoint = argv[1]});
    auto reader = service.subscribe();
    auto slow = service.subscribe();
    uint64_t burstEnd{};
    for (auto expected : {Status::valid, Status::noFix, Status::disconnected, Status::valid}) {
        auto end = Clock::now() + 8s;
        for (;;) {
            if (auto update = reader.take(); update && update->snapshot->status != Status::searching) {
                const auto& view = *update->snapshot;
                if (!burstEnd && view.status == Status::disconnected) continue;
                CHECK(view.status == expected);
                CHECK(view.health(gpsSource) && view.health(gpsSource)->bytes > 0);
                if (expected == Status::valid)
                    CHECK(view.endpoint == argv[1] && view.data[Q::Position].longitude_deg == -71);
                else
                    CHECK(!view.value(Q::Position));
                // One loss per TPV plus expiry of the selected position and
                // quality fields. The worker may publish several batches before
                // the daemon closes. Acknowledge only after the entire burst.
                if (expected == Status::valid) {
                    burstEnd = view.data.event_sequence + 300;
                    for (const auto& value : view.data.selected)
                        if (value.valid) ++burstEnd;
                }
                if (expected == Status::noFix && view.data.event_sequence < burstEnd) continue;
                std::cout << "ok" << std::endl;
                break;
            }
            CHECK(Clock::now() < end);
            std::this_thread::sleep_for(10ms);
        }
    }
    auto delayed = slow.take();
    CHECK(delayed && delayed->missed > 0 && delayed->events.size() == Selection::EventLimit);
    CHECK(delayed->snapshot->status == Status::valid);
    CHECK(!slow.take());
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
