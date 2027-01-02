#include "pilot/control.hpp"
#include <stdexcept>
#include <thread>

#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
using namespace helm::pilot;
using namespace std::chrono_literals;

int main(int argc, char** argv) {
    CHECK(argc == 2);
    Controller c(argv[1], "_default,A,B");
    auto wait = [&] {
        auto deadline = Clock::now() + 4s;
        while (c.pending()) {
            c.update();
            CHECK(Clock::now() < deadline);
            std::this_thread::sleep_for(5ms);
        }
    };
    CHECK(c.selected().empty() && !c.request(Action::engage, true));
    CHECK(c.selectNext() && c.selected() == "A");
    CHECK(!c.selectNext());
    wait();
    CHECK(c.state && !c.beginEngage(false) && !c.request(Action::engage, true));
    CHECK(!c.state->allows(Action::engage, true, c.state->received + 2s));
    CHECK(c.beginEngage(true) && c.confirming && !c.pending());
    CHECK(c.beginEngage(true) && !c.pending()); // Repeated initial button is not confirmation.
    CHECK(!c.request(Action::engage, false) && !c.confirming);
    CHECK(c.beginEngage(true));
    CHECK(c.selectNext() && c.selected() == "B" && !c.confirming);
    wait();
    CHECK(!c.request(Action::engage, true));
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
    CHECK(c.selected() == "A");
}
