#include "alarms/service.hpp"
#include <stdexcept>
using namespace helm::alarms;
using namespace std::chrono_literals;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
int main() {
    Clock::time_point time{};
    bool working = true;
    int tones{};
    Service s([&](bool play) { tones += play; return working; }, [&]{ return time; });
    Event one{{Condition::radar, "A"}, Severity::warning, "Guard zone"};
    Event two{{Condition::radar, "B"}, Severity::danger, "Guard zone"};
    s.report(one);
    s.report(two);
    s.tick();
    CHECK(tones == 1 && s.size() == 2 && s.first()->event.key == two.key);
    s.silence();
    time += 15s;
    s.report(two);
    s.tick();
    CHECK(tones == 1 && !s.first()->acknowledged);
    s.acknowledge(two.key);
    CHECK(s.size() == 2 && s.first()->acknowledged);
    two.severity = Severity::emergency;
    s.report(two);
    s.tick();
    CHECK(!s.first()->acknowledged && tones == 2);
    s.resolve(two.key);
    s.report(two);
    s.tick();
    CHECK(tones == 3 && s.history().size() == 8);
    working = false;
    time += 12s;
    s.tick();
    CHECK(s.soundFailed());
    working = true;
    s.test();
    CHECK(!s.soundFailed());
    s.resolve(one.key);
    s.resolve(two.key);
    s.gnss(true, false);
    s.tick();
    s.silence();
    int previous = tones;
    s.gnss(true, true);
    time += 1s;
    s.gnss(true, false);
    s.tick();
    CHECK(tones == previous && s.first()->silenced);
    s.gnss(true, true);
    time += 2s;
    s.gnss(true, true);
    CHECK(!s.first());
    s.gnss(true, false);
    s.tick();
    CHECK(tones == previous + 1);
    s.resolve({Condition::gnss, "ownship"});
    Depth depth;
    depth.sample(s, 2., 2., -50);
    CHECK(s.first()->event.message.find("-0.50") != std::string::npos);
    s.acknowledge(s.first()->event.key);
    depth.sample(s, 2., 2.1, 0);
    CHECK(s.first()->acknowledged);
    depth.sample(s, 2., {}, 0);
    CHECK(s.first()->event.status == Status::unavailable);
    depth.sample(s, 2., 2.1, 0);
    CHECK(s.first()->audible());
    depth.sample(s, 2., 2.3, 0);
    CHECK(!s.first());
    for (int i = 0; i < 500; ++i) {
        s.report(one);
        s.resolve(one.key);
    }
    CHECK(s.history().size() == 128 && s.history().back().event.status == Status::resolved);
}
