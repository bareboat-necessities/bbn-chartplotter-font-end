#include "vessel_data/api/service.hpp"
#include "vessel_data/core/model.hpp"
#include <iostream>
#include <stdexcept>

using namespace helm::vessel;
using namespace std::chrono_literals;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while(false)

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
    for (int i=0; i<12; ++i) {
        Service service;
        service.start({.mode=Mode::demo});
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
        service.start({.endpoint="off"});
        detached = service.subscribe();
        CHECK(service.snapshot()->status == Status::disabled);
        CHECK(!service.snapshot()->value(Q::Position));
    }
    CHECK(!detached.take());
}

int main(int argc, char **argv) try {
    if (argc == 1) {
        devices();
        lifecycle();
        return 0;
    }
    Service service;
    service.start({.endpoint=argv[1]});
    auto reader = service.subscribe();
    for (auto expected : {Status::valid, Status::noFix, Status::disconnected, Status::valid}) {
        auto end = Clock::now() + 8s;
        for (;;) {
            if (auto update = reader.take(); update && update->snapshot->status != Status::searching) {
                const auto& view = *update->snapshot;
                CHECK(view.status == expected);
                if (expected == Status::valid)
                    CHECK(view.endpoint == argv[1] && view.data[Q::Position].longitude_deg == -71);
                else
                    CHECK(!view.value(Q::Position));
                std::cout << "ok" << std::endl;
                break;
            }
            CHECK(Clock::now() < end);
            std::this_thread::sleep_for(10ms);
        }
    }
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
