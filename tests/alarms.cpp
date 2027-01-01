#include "alarms/service.hpp"
#include "app/launch.hpp"
#include <fstream>
#include <stdexcept>
using namespace helm::alarms;
using namespace std::chrono_literals;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
void limits() {
    for (size_t i = 0; i < Limits::count; ++i) {
        const auto& field = Limits::fields[i];
        for (auto bad : {"", "0", "-1", "inf", "nan", "1.0m", "1e500", "1000.001"}) {
            CHECK(!Limits::parse(i, bad));
            const std::string_view args[]{field.option, bad};
            try { (void)helm::parseLaunch(args); CHECK(false); } catch (const std::invalid_argument&) {}
        }
        CHECK(Limits::parse(i, ".01") == .01);
        CHECK(Limits::parse(i, std::to_string(field.maximum)) == field.maximum);
        CHECK(!Limits::parse(i, std::to_string(field.maximum + .01)));
    }
    Limits saved;
    saved.values = {.4, .7, 30, 2.5};
    auto file = std::filesystem::temp_directory_path() /
                ("limits-" + std::to_string(Clock::now().time_since_epoch().count()));
    CHECK(Limits::load(file)->values == Limits{}.values);
    CHECK(saved.save(file));
    const std::string_view args[]{"--close-nm=.1", "--shallow-metres", "off"};
    auto effective = Limits::load(file)->effective(helm::parseLaunch(args).alarmOverrides);
    auto limits = effective.encounters();
    CHECK(limits.close == .1 * 1852 && limits.cpa == .7 * 1852 && limits.horizon == 1800);
    CHECK(!effective.values[Limits::depth] && Limits::load(file)->values == saved.values);
    CHECK(!saved.save(file / "child"));
    std::ofstream(file) << "bad";
    CHECK(!Limits::load(file));
    std::ofstream(file) << R"({"version":1,"closeNm":0.1,"cpaNm":0.5,"tcpaMinutes":61,"shallowMetres":"off"})";
    CHECK(!Limits::load(file));
    CHECK(Limits{}.save(file) && Limits::load(file)->values == Limits{}.values);
    std::filesystem::remove(file);
}
int main() {
    limits();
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
    s.report(two);
    depth.sample(s, 2., 1., 0);
    CHECK(s.size() == 2);
    depth.sample(s, 0, {}, 0);
    CHECK(s.size() == 1 && s.first()->event.key == two.key);
    depth.sample(s, 2., 2.1, 0);
    CHECK(s.size() == 1);
    depth.sample(s, 2., {}, 0);
    CHECK(s.size() == 2);
    depth.sample(s, 2., 1.9, 0);
    CHECK(s.size() == 2);
    for (int i = 0; i < 500; ++i) {
        s.report(one);
        s.resolve(one.key);
    }
    CHECK(s.history().size() == 128 && s.history().back().event.status == Status::resolved);
}
