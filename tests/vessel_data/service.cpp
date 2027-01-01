#include "vessel_data/api/service.hpp"
#include "vessel_data/core/model.hpp"
#include "vessel_data/connections/gpsd/watch.hpp"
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
