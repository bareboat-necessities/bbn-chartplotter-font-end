#include "pilot/control.hpp"
#include <stdexcept>
#include <thread>

#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
using namespace helm::pilot;
using namespace std::chrono_literals;

int main(int argc, char** argv) {
    CHECK(argc == 2);
    Controller c(argv[1], "_default,C:SeaTalk1,D:NMEA0183,A:Pypilot,A,B:NMEA2000");
    auto wait = [&] {
        auto deadline = Clock::now() + 4s;
        while (c.pending()) {
            c.update();
            CHECK(Clock::now() < deadline);
            std::this_thread::sleep_for(5ms);
        }
    };
    CHECK(c.selected().empty() && !c.request(Action::engage, true));
    // Protocol names alone never grant any capability.
    CHECK(c.selectNext() && c.protocol() == "SeaTalk1");
    wait();
    CHECK(c.state && !c.beginEngage(true) && !c.advanceGuide());
    CHECK(c.selectNext() && c.protocol() == "NMEA0183");
    wait();
    CHECK(!c.state && !c.beginEngage(true) && !c.advanceGuide());
    CHECK(c.selectNext() && c.selected() == "A");
    CHECK(!c.selectNext());
    wait();
    CHECK(c.state && !c.beginEngage(false) && !c.request(Action::engage, true));
    CHECK(!c.state->allows(Action::engage, true, c.state->received + 2s));
    CHECK(c.protocol() == "Pypilot" && c.advanceGuide());
    CHECK(!c.beginEngage(true) && !c.request(Action::engage, true) && !c.selectNext());
    c.cancelGuide();
    for (size_t i = 1; i <= Controller::steps; ++i) CHECK(c.advanceGuide() && c.guideStep() == i);
    CHECK(c.advanceGuide() && !c.guiding());
    CHECK(c.beginEngage(true) && c.confirming && !c.pending());
    CHECK(c.beginEngage(true) && !c.pending()); // Repeated initial button is not confirmation.
    CHECK(!c.request(Action::engage, false) && !c.confirming);
    CHECK(c.beginEngage(true));
    CHECK(c.selectNext() && c.selected() == "B" && !c.confirming);
    wait();
    CHECK(!c.request(Action::engage, true));
    CHECK(c.protocol() == "NMEA2000" && !c.advanceGuide());
    auto engage = [&] {
        CHECK(c.beginEngage(true) && c.confirming);
        CHECK(c.request(Action::engage, true) && !c.confirming);
        CHECK(!c.selectNext() && !c.request(Action::engage, true));
        wait();
    };
    engage();
    CHECK(!c.state && !c.message.empty());
    auto reconnect = [&] {
        std::this_thread::sleep_for(800ms);
        c.update();
        wait();
        CHECK(c.state && !c.state->engaged && !c.confirming);
    };
    reconnect();
    engage();
    CHECK(!c.state && !c.message.empty());
    reconnect();
    engage();
    CHECK(c.state && c.state->engaged && !c.selectNext());
    CHECK(c.request(Action::starboard, true));
    wait();
    CHECK(c.state && c.state->degrees && *c.state->degrees > 90);
    CHECK(c.request(Action::standby, false));
    wait();
    CHECK(c.state && !c.state->engaged && c.selectNext());
    wait();
    CHECK(c.selected() == "C");
}
