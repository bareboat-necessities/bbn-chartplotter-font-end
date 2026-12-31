#include "radar/client.hpp"
#include <iostream>
using namespace helm::radar;
#define CHECK(expr)                                                                                                \
    do {                                                                                                           \
        if (!(expr)) throw std::runtime_error(#expr);                                                              \
    } while (false)
int main(int argc, char **argv) {
    CHECK(argc == 3);
    Selection source{argv[1], "A"};
    const std::string mode = argv[2];
    Client c(mode != "no-compass");
    auto wait = [&](auto predicate) {
        auto end = Clock::now() + 8s;
        for (;;) {
            auto update = c.take();
            if (predicate(update)) return update.state;
            if (Clock::now() >= end)
                throw std::runtime_error("Mock timeout: " + update.state.connection + " " + update.state.command);
            std::this_thread::sleep_for(10ms);
        }
    };
    if (mode == "emulator") {
        source.id = "emu0001";
        c.display(source, Client::ppi | Client::overlay);
        unsigned count{}, registered{};
        auto started = Clock::now();
        auto state = wait([&](auto &update) {
            for (auto &batch : update.batches)
                for (auto &o : batch) {
                    ++count;
                    registered += o.spoke.bearing && o.spoke.antenna && o.spoke.deadline > Clock::now();
                }
            const auto rowsPerTurn = update.state.source.slots / (update.state.source.sparse ? 4u : 1u);
            return rowsPerTurn && count >= rowsPerTurn && Clock::now() - started > 5500ms;
        });
        std::cout << state.power() << ", registered " << registered << "/" << count << ", bytes " << state.bytes
                  << ", drops " << state.dropped << ", rejected " << state.rejected << std::endl;
        CHECK(!state.authorized && registered == count && !state.rejected && state.power() == "TX");
        return 0;
    }
    if (mode == "range" || mode == "replay") {
        c.display(source, Client::ppi | Client::overlay);
        auto old = wait([](auto &u) { return u.state.range == 2000 && !u.batches.empty(); });
        c.authorize(true);
        if (mode == "replay") CHECK(old.source.replay && !c.take().state.authorized);
        const int expected = mode == "replay" ? 2000 : 500;
        auto updated = wait([&](auto &u) {
            if (u.state.source.generation <= old.source.generation || u.batches.empty()) return false;
            for (auto &batch : u.batches)
                for (auto &o : batch) CHECK(o.spoke.rangeMeters == expected);
            return true;
        });
        auto next = wait([&](auto &u) { return u.state.dropped && !u.batches.empty(); });
        CHECK(next.range == expected && next.source.generation == updated.source.generation);
        return 0;
    }
    c.display({argv[1], ""}, Client::settings);
    wait([](auto &u) { return u.state.radars.contains("A"); });
    c.display(source, Client::ppi);
    auto ready = [](auto &u) { return u.state.online && u.state.rejected && !u.batches.empty(); };
    auto s = wait(ready);
    CHECK(s.range == 1000 && !s.authorized && s.values.at("gain").at("value") == 51);
    if (mode == "no-compass") CHECK(!s.nav.heading && s.nav.course == 1.2 && s.nav.gps);
    Intent cmd{"gain", {{"value", 60}, {"auto", false}}};
    CHECK(!c.send(cmd));
    c.display(source, Client::ppi | Client::overlay);
    CHECK(wait(ready).source.generation == s.source.generation);
    c.display(source, Client::overlay);
    CHECK(wait(ready).source.generation == s.source.generation);
    c.display(source, 0);
    std::this_thread::sleep_for(200ms);
    CHECK(!c.take().state.online);
    c.display(source, Client::ppi);
    CHECK(wait(ready).source.generation > s.source.generation);
    if (mode == "slow-refresh") {
        auto last = Clock::now();
        wait([&](auto &u) {
            CHECK(u.state.online && Clock::now() - last < 1s);
            if (!u.batches.empty()) last = Clock::now();
            return u.state.radars.contains("C");
        });
    }
    if (mode == "revoke") {
        c.authorize(true);
        CHECK(c.send({"gain", {{"value", 59}, {"auto", false}}}));
        c.authorize(false);
        // The worker may already have taken the first command. In that
        // case the mock refuses it. A queued command must be cancelled.
        auto result = wait([](auto &u) {
            return u.state.command == "Cancelled" || u.state.command == "Refused";
        });
        CHECK(!result.authorized);
        wait([](auto &u) { return u.state.values.at("gain").at("value") == 52; });
        CHECK(c.take().state.command == result.command);
        c.authorize(true);
        CHECK(c.send(cmd));
        wait([](auto &u) { return u.state.command == "Confirmed"; });
    }
    if (mode == "unsupported" || mode == "disabled" || mode == "targets") {
        c.authorize(true);
        Intent acquire{"", {{"bearing", 0.5}, {"distance", 500}}, Intent::acquire};
        if (mode != "targets") {
            CHECK(!s.targetsSupported && !c.send(acquire));
            CHECK(wait(ready).writable("gain"));
        } else {
            CHECK(s.targetsSupported && c.send(acquire));
            wait([](auto &u) { return u.state.command == "Confirmed" && u.state.targets.contains("7"); });
            CHECK(c.send({"7", {}, Intent::cancel}));
            wait([](auto &u) { return u.state.command == "Confirmed" && u.state.targets.empty(); });
        }
    }
    if (mode == "reconnect") {
        auto generation = wait(ready).source.generation;
        c.authorize(true);
        auto fresh = wait([&](auto &u) { return ready(u) && u.state.source.generation > generation; });
        CHECK(!fresh.authorized && !c.send(cmd));
    }
    if (mode == "failure" || mode == "http-error" || mode == "no-reply") {
        c.authorize(true);
        CHECK(c.send(cmd));
        bool readback = mode == "no-reply";
        wait([&](auto &u) { return u.state.command == (readback ? "Unconfirmed" : "Refused"); });
        CHECK(c.take().state.values.at("gain").at("value") == (readback ? 50 : 51));
    }
    if (mode == "commands") {
        c.authorize(true);
        CHECK(c.send(cmd));
        CHECK(!c.send(cmd));
        wait([](auto &u) { return u.state.command == "Confirmed"; });
        wait([](auto &u) { return !u.state.writable("gain"); });
        CHECK(!c.send(cmd));
    }
    c.display(source, 0);
    std::cout << "Mock lifecycle passed\n";
}
