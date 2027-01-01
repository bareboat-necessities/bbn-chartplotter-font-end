#include "vessel_data/replay/journal.hpp"
#include "vessel_data/events/mailbox.hpp"
#include <fstream>
#include <cstring>
#include <algorithm>
#include <stdexcept>
#include <iostream>

using namespace helm::vessel;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) throw std::runtime_error(#x);                                                              \
    } while (false)

int main() try {
    auto dir =
        fs::temp_directory_path() / ("voyage-" + std::to_string(Clock::now().time_since_epoch().count()));
    CHECK(fs::create_directory(dir));
    struct Cleanup {
        fs::path dir;
        ~Cleanup() {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    } cleanup{dir};
    auto file = dir / "test.jsonl";
    Model model;
    Time t{Clock::time_point{100s}, Utc::time_point{1700000000s}};
    auto box = std::make_unique<Mailbox>();
    {
        Recorder writer(file, 65536);
        CHECK(model.read(R"({"class":"TPV","mode":3,"lat":48,"lon":8,"device":"fixture"})", t));
        auto& table = model.store.model().ais.targets;
        auto& target = table.touch(123456789, micros(t));
        target.latitude_deg.set(42, micros(t));
        target.longitude_deg.set(8, micros(t));
        target.last_position_update_us = micros(t);
        target.true_heading_deg.set(0, micros(t) - 29000000);
        target.course_over_ground_deg.set(90, micros(t));
        target.navigation_status.set(14, micros(t) - 1);
        target.rate_of_turn_deg_min.set(-12, micros(t));
        target.class_known = target.class_b = true;
        target.position_accuracy = true;
        target.length_m.set(34, micros(t));
        std::strcpy(target.safety_text, "SAFETY");
        target.safety_us = micros(t);
        std::strcpy(target.call_sign, "ABCD");
        table.notify(ship_data_model::AisEvent::Updated, 123456789, micros(t));
        // Both broadcasts arrive in a single publication interval. Record the
        // newest text, but retain the newer activation over the older test status.
        auto& beacon = table.touch(972123456, micros(t) - 1);
        beacon.navigation_status.set(15, micros(t) - 2);
        std::strcpy(beacon.safety_text, "MOB ACTIVE");
        beacon.safety_us = micros(t) - 1;
        table.notify(ship_data_model::AisEvent::Updated, 972123456, micros(t) - 1);
        std::strcpy(beacon.safety_text, "ASSISTANCE");
        beacon.safety_us = micros(t);
        table.notify(ship_data_model::AisEvent::Updated, 972123456, micros(t));
        box->publish(model, t);
        CHECK(writer.append(*box, t));
        t.monotonic += 2s;
        t.utc += 2s;
        model.disconnect(t);
        table.notify(ship_data_model::AisEvent::Expired, 123456789, micros(t));
        table.notify(ship_data_model::AisEvent::Expired, 972123456, micros(t));
        CHECK(model.traffic.activations.empty());
        box->publish(model, t);
        CHECK(writer.append(*box, t));
        auto complete = fs::file_size(file);
        auto shortWrite = [](const void* data, size_t width, size_t count, std::FILE* out) {
            return std::fwrite(data, width, count / 2, out);
        };
        CHECK(!writer.append(*box, t, shortWrite));
        CHECK(fs::file_size(file) == complete);
    }
    // A crash can leave a torn tail even if the normal rollback path works.
    std::ofstream(file, std::ios::app) << R"({"v":1,)";
    Service service;
    service.start({.mode = Mode::replay, .endpoint = "127.0.0.1:1", .replay = file, .paused = true});
    auto reader = service.subscribe();
    auto wait = [&](auto expected) {
        auto end = Clock::now() + 3s;
        do {
            if (auto u = reader.take(); u && u->snapshot->status == expected) return *u;
            std::this_thread::sleep_for(5ms);
        } while (Clock::now() < end);
        throw std::runtime_error("Timed out in replay");
    };
    auto first = wait(Status::valid);
    CHECK(first.snapshot->mode == Mode::replay && first.snapshot->value(Q::Position) == 48);
    CHECK(first.snapshot->device == "fixture" && first.snapshot->data[Q::Position].source == gpsSource);
    auto inspect = [](const TrafficUpdate& update) {
        CHECK(update.changes.size() == 2);
        auto find = [&](int id) {
            auto it = std::ranges::find(update.changes, id, &TargetChange::mmsi);
            CHECK(it != update.changes.end() && it->target);
            return it->target->details;
        };
        const auto beacon = find(972123456);
        CHECK(beacon.safety == "ASSISTANCE" && beacon.status == 15);
        CHECK(beacon.activation().state == Beacon::active && beacon.activation().timeUs == 99999999);
        return find(123456789);
    };
    const auto details = inspect(first.traffic);
    CHECK(details.status == 14 && details.statusUs == 99999999 && details.turnDegMin == -12);
    CHECK(details.kind == Kind::classB && details.highAccuracy == true && details.raim == false);
    CHECK(details.lengthM == 34 && !details.beamM && details.safety == "SAFETY" && details.callSign == "ABCD");
    CHECK(service.playback().paused);
    CHECK(details.headingUs == 71000000 && details.courseUs == 100000000);
    service.seek(1500ms);
    auto gap = wait(Status::valid);
    CHECK(gap.snapshot->replayTick(service.playback().position) - details.headingUs == 30500000);
    service.seek(2s);
    auto end = wait(Status::disconnected);
    CHECK(!end.snapshot->value(Q::Position) && end.discontinuity && end.traffic.reset && end.traffic.changes.empty());
    CHECK(!reader.sample(Q::Position, t.utc - 2s));
    service.seek(0ms);
    auto start = wait(Status::valid);
    CHECK(start.discontinuity && start.traffic.reset);
    CHECK(inspect(start.traffic) == details);
    CHECK(start.snapshot->replayTick(service.playback().position) - details.headingUs == 29000000);
    CHECK(!service.speed(0) && !service.speed(128) && service.speed(16));
    service.pause(false);
    CHECK(!wait(Status::disconnected).events.empty());
    service.start({.endpoint = "off"});
    CHECK(!reader.take() && !service.snapshot()->value(Q::Position));
    service.start({.mode = Mode::demo, .record = dir / "demo", .limitBytes = 8});
    service.stop();
    CHECK(fs::file_size(dir / "demo") <= 8);
    auto size = fs::file_size(file);
    unsigned wakes{};
    service.start({.mode = Mode::demo, .record = file}, [&] { ++wakes; });
    service.stop();
    CHECK(wakes == 1 && fs::file_size(file) == size);
    std::ofstream(dir / "bad") << "[1,-1]\n";
    service.start({.mode = Mode::replay, .replay = dir / "bad"});
    for (int i = 0; i < 100 && !service.playback().error; ++i)
        std::this_thread::sleep_for(10ms);
    CHECK(service.playback().error && !service.snapshot()->value(Q::Position));
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
