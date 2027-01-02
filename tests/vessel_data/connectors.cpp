#include "vessel_data/api/service.hpp"
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

using namespace helm::vessel;
using namespace std::chrono_literals;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) throw std::runtime_error(#x);                                                              \
    } while (false)

int main(int argc, char** argv) try {
    CHECK(argc >= 4);
    Options options{.endpoint = "off"};
    options.inputs = {{11, Protocol::nmea0183, Transport::tcp, "127.0.0.1", std::stoi(argv[1]), 100},
                      {12, Protocol::nmea0183, Transport::udp, "0.0.0.0", std::stoi(argv[2]), 50}};
    if (*argv[3]) options.inputs.push_back({13, Protocol::nmea0183, Transport::serial, argv[3], 4800, 150});
    options.inputs.push_back({14, Protocol::ais, Transport::tcp, "127.0.0.1", std::stoi(argv[4]), 500});
    if (argc > 5) options.signalk = argv[5];
    Service service;
    service.start(options);
    auto reader = service.subscribe();
    if (*argv[3]) {
        auto alias = std::getenv("TEST_SERIAL_ALIAS");
        CHECK(alias);
        CHECK(service.test({15, Protocol::nmea0183, Transport::serial, alias, 9600}));
        auto end = Clock::now() + 2s;
        while (service.probe().state == ProbeState::testing && Clock::now() < end)
            std::this_thread::sleep_for(10ms);
        CHECK(service.probe().state == ProbeState::busy);
    }
    auto wait = [&](auto ready) {
        auto end = Clock::now() + 4s;
        do {
            if (auto update = reader.take(); update && ready(*update->snapshot)) {
                std::cout << "ok" << std::endl;
                return;
            }
            std::this_thread::sleep_for(10ms);
        } while (Clock::now() < end);
        throw std::runtime_error("Timed out waiting for selected readings");
    };
    // A TCP accept may happen before the service binds its UDP socket.
    wait([](const Snapshot& s) {
        for (const auto& channel : s.connections)
            if (channel.id == 12) return channel.connected;
        return false;
    });
    wait([](const Snapshot& s) {
        return s.value(Q::Position) == 48 && s.value(Q::SpeedOverGroundKn) == 8.5 &&
               s.data[Q::Position].source == 11 &&
               std::abs(s.value(Q::ApparentWindKn).value_or(0) - 12.2) < .001;
    });
    wait([](const Snapshot& s) {
        return s.value(Q::Position) == 49 && s.data[Q::Position].peer != 0 &&
               !s.value(Q::SpeedOverGroundKn) && !s.value(Q::CourseTrueDeg);
    });
    wait([](const Snapshot& s) { return !s.value(Q::ApparentWindKn) && !s.value(Q::ApparentWindDeg); });
    if (*argv[3]) {
        wait([](const Snapshot& s) {
            return s.value(Q::HeadingMagneticDeg) == 91.5 && s.value(Q::MagneticVariationDeg) == -3 &&
                   s.data[Q::HeadingMagneticDeg].source == 13;
        });
        wait([](const Snapshot& s) {
            for (const auto& link : s.connections)
                if (link.id == 13)
                    return !link.connected && link.errors && !s.value(Q::HeadingMagneticDeg) &&
                           s.value(Q::Position) == 49;
            return false;
        });
    }
    auto traffic = service.subscribe().take();
    CHECK(traffic && traffic->traffic.changes.size() == 1);
    auto target = traffic->traffic.changes.front().target;
    CHECK(target && target->position && !target->remote && target->mmsi > 0);
    CHECK(target->details.kind == Kind::classA && target->details.positionSource == 14);
    CHECK(target->details.highAccuracy.has_value() && target->details.raim.has_value());
    CHECK(target->details.speedUs == target->position->timeUs && target->speedKn == 0.);
    CHECK(traffic->snapshot->data[Q::Position].source != 14);
    const auto* ais = traffic->snapshot->health(14);
    CHECK(ais && ais->bytes > 0 && ais->messages == 1 && ais->lastAcceptedUs);
    CHECK(ais->lastAisUs == ais->lastAcceptedUs);
    CHECK(!traffic->snapshot->health(12)->lastAisUs);
    CHECK(traffic->snapshot->health(12)->lastPeer == traffic->snapshot->data[Q::Position].peer);
    CHECK(!traffic->snapshot->health(99));
    CHECK(service.test(options.inputs.front()));
    auto deadline = Clock::now() + 3s;
    while (service.probe().state == ProbeState::testing && Clock::now() < deadline)
        std::this_thread::sleep_for(10ms);
    CHECK(service.probe().state == ProbeState::received && service.probe().bytes > 0);
    CHECK(service.snapshot()->value(Q::Position) == 49);
    auto probe = [&](Input draft) {
        CHECK(service.test(draft));
        auto end = Clock::now() + 7s;
        while (service.probe().state == ProbeState::testing && Clock::now() < end)
            std::this_thread::sleep_for(10ms);
        return service.probe().state;
    };
    if (*argv[3]) {
        auto held = std::getenv("TEST_BUSY_SERIAL");
        CHECK(held);
        CHECK(probe({15, Protocol::ubx, Transport::serial, held, 9600}) == ProbeState::busy);
    }
    CHECK(probe(options.inputs[1]) == ProbeState::busy);
    auto occupied = std::getenv("TEST_BUSY_UDP");
    CHECK(occupied);
    CHECK(probe({15, Protocol::ais, Transport::udp, "127.0.0.1", std::stoi(occupied)}) == ProbeState::busy);
    CHECK(probe({15, Protocol::ais, Transport::udp, "invalid", 1234}) == ProbeState::failed);
    CHECK(service.snapshot()->value(Q::Position) == 49);
    {
        // A recording starts and stops in a running session, which keeps its links and values.
        auto until = [&](auto ready) {
            const auto end = Clock::now() + 3s;
            const auto answered = [&] {
                const auto state = service.playback();
                return !state.pending && ready(state);
            };
            while (!answered() && Clock::now() < end) std::this_thread::sleep_for(10ms);
            CHECK(answered());
            CHECK(service.snapshot()->value(Q::Position) == 49);
        };
        const auto file = std::filesystem::temp_directory_path() /
                          ("voyage-" + std::to_string(Clock::now().time_since_epoch().count()) + ".jsonl");
        CHECK(!service.playback().recording && service.record(file));
        until([](const Playback& p) { return p.recording; });
        CHECK(service.record({}));
        until([](const Playback& p) { return !p.recording && !p.error; });
        CHECK(service.record(file / "missing" / "folder"));
        until([](const Playback& p) { return !p.recording && p.error; });
        CHECK(service.record({}));
        until([](const Playback& p) { return !p.error; });
        Service replay;
        replay.start({.mode = Mode::replay, .replay = file});
        auto voyage = replay.subscribe();
        bool found{};
        for (auto end = Clock::now() + 3s; !found && Clock::now() < end; std::this_thread::sleep_for(10ms))
            if (auto update = voyage.take()) found = update->snapshot->value(Q::Position) == 49;
        CHECK(found && !replay.record(file));
        replay.stop();
        std::filesystem::remove(file);
    }
    if (argc == 5) {
        // Use the now closed listener after stopping the live session.
        service.start({.endpoint="off"});
        CHECK(probe(options.inputs[1])==ProbeState::silent);
        CHECK(!service.snapshot()->value(Q::Position));
        CHECK(service.test(options.inputs[1]));
        service.cancelTest();
        CHECK(service.probe().state==ProbeState::idle);
#ifndef _WIN32
        // A cancelled probe must release its port even with no live inputs
        // or further requests to wake the service.
        auto path = std::getenv("TEST_FREE_SERIAL");
        CHECK(path);
        int guard = ::open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
        CHECK(guard >= 0);
        CHECK(service.test({15, Protocol::ubx, Transport::serial, path, 9600}));
        auto end = Clock::now() + 2s;
        while (!service.probe().open && Clock::now() < end)
            std::this_thread::sleep_for(10ms);
        CHECK(service.probe().open && flock(guard, LOCK_EX | LOCK_NB) != 0);
        service.cancelTest();
        end = Clock::now() + 2s;
        while (flock(guard, LOCK_EX | LOCK_NB) != 0 && Clock::now() < end)
            std::this_thread::sleep_for(10ms);
        CHECK(flock(guard, LOCK_EX | LOCK_NB) == 0);
        ::close(guard);
#endif
    }
    auto start = Clock::now();
    service.stop();
    CHECK(Clock::now() - start < 1s);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
