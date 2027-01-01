#include "vessel_data/core/model.hpp"
#include <signalk_mini/nmea0183_input.hpp>
#include <cmath>
#include <stdexcept>
#include <cstdio>
using namespace helm::vessel;
using signalk_mini::ReceiverId;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) throw std::runtime_error(#x);                                                              \
    } while (false)

namespace {
struct Fixture {
    Model model;
    signalk_mini::Nmea0183Input<double> input{model.store};
    uint64_t time{10000000};
    void send(ReceiverId rx, std::string body) {
        char suffix[4];
        unsigned sum = 0;
        for (auto c : body)
            sum ^= c;
        std::snprintf(suffix, sizeof suffix, "*%02X", sum);
        input.feed_line(((body.starts_with("AI") ? "!" : "$") + body + suffix).c_str(), rx.source, time++,
                        true, ship_data_model::SensorSource::tcp, rx.peer);
    }
    auto snapshot() { return model.store.snapshot(time); }
};
constexpr auto a = "GPRMC,123519,A,4800.000,N,01131.000,E,8.5,084.4,311226,003.1,W";
constexpr auto b = "GPRMC,123519,A,4900.000,N,01131.000,E,2.5,184.4,311226,003.1,W";
void checkPeers(ReceiverId first, ReceiverId second) {
    Fixture f;
    f.send(first, a);
    auto before = f.snapshot();
    f.send(second, b);
    auto selected = f.snapshot();
    for (auto q : {Q::Position, Q::SpeedOverGroundKn, Q::CourseTrueDeg}) {
        CHECK(selected[q].valid && selected[q].receiver() == second);
        CHECK(before[q].valid && before[q].receiver() == first);
    }
    CHECK(selected[Q::Position].value == 49 && selected[Q::SpeedOverGroundKn].value == 2.5);
    CHECK(std::abs(selected[Q::CourseTrueDeg].value - 184.4) < .001);
    auto part1 = "AIVDM,2,1,7,B,51mg=5@2Fe3t<4hk7;=@E=B1HE=<Dh000000,0";
    auto part2 = "AIVDM,2,2,7,B,000U1PR347?os;B0DPSlP00000000000000,2";
    auto& mmsi = f.model.store.model().ais.static_voyage.mmsi;
    f.send(first, part1);
    f.send(second, part2);
    CHECK(!mmsi.valid);
    f.send(second, part1);
    f.input.disconnect(second.source, second.peer, ++f.time);
    auto after = f.snapshot();
    for (auto q : {Q::Position, Q::SpeedOverGroundKn, Q::CourseTrueDeg})
        CHECK(!after.changed(q, before));
    f.send(second, part2);
    CHECK(!mmsi.valid);
    f.send(first, part2);
    CHECK(mmsi.valid);
    TrafficLog log;
    auto publish = [&] {
        f.model.traffic.tick(f.model.store, ++f.time);
        log.flush(f.model.traffic, f.model.store.model().ais.targets);
    };
    publish();
    const auto& ship = log.live.at(123456789);
    CHECK(!ship->position && ship->details.imo == 9876543 && ship->details.shipType == 37);
    CHECK(ship->details.callSign == "CALL123" && ship->details.destination == "HARBOR");
    CHECK(!f.input.feed_line("!AIVDM,1,1,,A,11mg=5@P0oreDP8GD@44lRmD0000,0*00",
                             first.source, ++f.time, true, ship_data_model::SensorSource::tcp, first.peer));
    publish();
    CHECK(!ship->position);
    f.send(first, "AIVDM,1,1,,A,11mg=5@P0oreDP8GD@44lRmD0000,0");
    publish();
    CHECK(ship->position && ship->details.kind == Kind::classA && ship->headingDeg == 90.);
    CHECK(ship->details.positionSource == first.source && ship->details.highAccuracy.has_value());
    CHECK(ship->details.callSign == "CALL123");
    // A late VDO removes the former target even if VDM continues on the other input.
    f.send(second, "AIVDO,1,1,,A,11mg=5@P0oreDP8GD@44lRmD0000,0");
    publish();
    CHECK(log.live.empty());
    f.send(first, "AIVDM,1,1,,A,11mg=5@P0oreDP8GD@44lRmD0000,0");
    publish();
    CHECK(log.live.empty());
}
} // namespace
int main() {
    for (auto peer : {ReceiverId{12, 0}, ReceiverId{11, 42}}) {
        ReceiverId other{11, peer.peer ? 43u : 0u};
        checkPeers(peer, other);
        checkPeers(other, peer);
    }
    {
        Fixture local;
        local.model.status = Status::disabled;
        local.send(11, a);
        Time now{Clock::time_point{std::chrono::seconds(11)}, {}};
        auto view = local.model.snapshot(now);
        CHECK(view.status == Status::valid && view.gpsStatus == Status::disabled);
        now.monotonic += std::chrono::seconds(5);
        view = local.model.snapshot(now);
        CHECK(view.status == Status::stale && view.gpsStatus == Status::disabled);
    }
    {
        Fixture group;
        auto& selection = group.model.selection;
        selection.set_priority(11, 1000);
        selection.set_recovery(500000);
        DeviceSources sources;
        sources.ids[size_t(Device::gnss)] = 12;
        sources.ids[size_t(Device::wind)] = 200;
        applyPreferences(selection, sources);
        group.send({12, 33}, b);
        group.send({12, 33}, "SDDPT,6.5,0");
        group.send(206, "IIMWV,050.0,R,12.2,N,A");
        group.send(11, "IIMWV,030.0,R,10.2,N,A");
        group.send(11, a);
        group.send(11, "SDDPT,5.0,-1.5");
        auto frame = group.snapshot();
        for (auto q : {Q::Position, Q::SpeedOverGroundKn, Q::CourseTrueDeg})
            CHECK(frame[q].receiver() == ReceiverId(12, 33));
        CHECK(frame[Q::DepthTransducerM].source == 11 && frame[Q::DepthOffsetM].source == 11);
        CHECK(frame[Q::ApparentWindDeg].source == 206 && frame[Q::ApparentWindKn].source == 206);
        group.send({12, 33}, "GPRMC,123521,V,,,,,,,311226,,,N");
        CHECK(group.snapshot()[Q::Position].source == 11);
        group.send({12, 33}, "GPRMC,123522,A,4900.000,N,01131.000,E,2.5,184.4,311226,,,A");
        CHECK(group.snapshot()[Q::Position].source == 11);
        group.time += 500001;
        CHECK(group.snapshot()[Q::Position].source == 12);
        applyPreferences(selection, {});
        CHECK(group.snapshot()[Q::Position].source == 11);
    }
    Fixture f;
    f.model.selection.set_priority(11, 100);
    f.model.selection.set_recovery(500000);
    f.send(11, a);
    CHECK(f.snapshot()[Q::Position].source == 11);
    f.send(12, b);
    f.send(11, "GPRMC,123521,V,,,,,,,311226,,,N");
    CHECK(f.snapshot()[Q::Position].source == 12);
    f.send(11, "GPRMC,123522,A,4800.000,N,01131.000,E,8.5,084.4,311226,,,A");
    CHECK(f.snapshot()[Q::Position].source == 12);
    f.time += 500001;
    CHECK(f.snapshot()[Q::Position].source == 11);
    f.model.selection.set_independent_motion(13);
    f.model.selection.set_priority(13, 150);
    f.send(13, "GPVTG,105.0,T,,M,4.0,N,7.408,K,A");
    f.model.selection.set_priority(14, 200);
    f.send(14, "HCHDG,091.5,,,003.0,W");
    f.send(14, "IIMWD,280,T,275,M,12,N,6.17,M");
    f.send(14, "IIMWV,050.0,T,12.2,N,A");
    f.time += 500001;
    auto s = f.snapshot();
    CHECK(s[Q::Position].source == 11 && s[Q::SpeedOverGroundKn].independent &&
          s[Q::SpeedOverGroundKn].value == 4);
    CHECK(s[Q::HeadingMagneticDeg].value == 91.5 && s[Q::MagneticVariationDeg].value == -3);
    CHECK(!s[Q::HeadingTrueDeg].valid);
    CHECK(s[Q::TrueWindDirectionDeg].value == 280 && s[Q::TrueWindAngleDeg].value == 50);
}
