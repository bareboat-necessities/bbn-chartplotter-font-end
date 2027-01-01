// Run against every proposed Mini revision before exposing the affected
// receivers in the helm. Do not work around parser defects in the front end.
#include <signalk_mini/nmea0183_input.hpp>
#include <signalk_mini/signalk_input.hpp>
#include <cmath>
#include <iostream>

using namespace signalk_mini;
using Q = Quantity;

struct Replay {
    NavigationState<double> selection;
    ModelStore<double> store;
    Nmea0183Input<double> nmea{store};
    Replay() { store.set_navigation(&selection); }
    void send(std::string body, SourceId id) {
        char check[4];
        std::snprintf(check, sizeof(check), "*%02X",
                      unsigned(nmea0183_connector::nmea_checksum_body(body.c_str())));
        nmea.feed_line(("$" + body + check).c_str(), id, 10000000);
    }
};

int main() {
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) {
            std::cerr << "Mini failed: " << what << '\n';
            ++failures;
        }
    };
    {
        Replay r;
        r.send("GPRMC,123519,A,4800.000,N,01131.000,E,8.5,084.4,311226,003.1,W", 11);
        r.nmea.feed_line("$GPVTG,272.0,T,,M,18.0,N,33.336,K,N*XX", 11, 10000000);
        const auto healthy = r.store.snapshot(10000000);
        check(healthy[Q::SpeedOverGroundKn].valid && healthy[Q::SpeedOverGroundKn].value == 8.5 &&
                  healthy[Q::CourseTrueDeg].valid && std::abs(healthy[Q::CourseTrueDeg].value - 84.4) < .001,
              "bad checksum changed motion");
        r.send("GPVTG,272.0,T,,M,18.0,N,33.336,K,N", 11);
        auto s = r.store.snapshot(10000000);
        check(s[Q::Position].valid && !s[Q::SpeedOverGroundKn].valid && !s[Q::CourseTrueDeg].valid, "VTG N");
        r.send("GPRMC,123521,V,,,,,,,311226,,,N", 11);
        s = r.store.snapshot(10000000);
        check(!s[Q::Position].valid && !s[Q::SpeedOverGroundKn].valid && !s[Q::CourseTrueDeg].valid,
              "loss after VTG N");
    }
    for (auto tail : {"INVALID", "", "0.5"}) {
        Replay r;
        r.send("SDDPT,12.5,-1.5", 11);
        r.send(std::string("SDDPT,8.5,") + tail, 12);
        auto s = r.store.snapshot(10000000);
        auto& offset = s[Q::DepthOffsetM];
        check(s[Q::DepthTransducerM].valid && s[Q::DepthTransducerM].value == 8.5 &&
                  (std::string_view(tail) == "0.5"
                       ? offset.valid && offset.source == 12 && offset.value == 0.5
                       : !offset.valid),
              "same-tick DPT offset");
    }
    for (auto [path, q] : {std::pair{"navigation.headingTrue", Q::HeadingTrueDeg},
                           {"navigation.courseOverGroundTrue", Q::CourseTrueDeg},
                           {"navigation.speedOverGround", Q::SpeedOverGroundKn},
                           {"environment.depth.belowTransducer", Q::DepthTransducerM},
                           {"environment.wind.speedApparent", Q::ApparentWindKn}}) {
        Replay r;
        SignalKInput<double> input(r.store);
        auto t = ship_data_model::midnight_us(2026, 12, 31) + 5000000;
        input.initial(R"({"self":"boat","vessels":{"boat":{}}})", 1, t);
        uint64_t now = 10;
        auto put = [&](int second, const char* value) {
            std::string json = R"({"updates":[{"$source":"test","timestamp":"2026-12-31T00:00:0)";
            json += std::to_string(second) + R"(Z","values":[{"path":")" + path + R"(","value":)" + value +
                    "}]}]}";
            input.delta(json, ++now, t);
            return r.store.snapshot(now)[q];
        };
        input.delta(
            R"({"updates":[{"$source":"test","timestamp":"2026-12-31T00:00:01Z","values":[{"path":"navigation.position","value":{"latitude":48,"longitude":11}}]}]})",
            now, t);
        auto good = put(3, "1.5707963267948966");
        auto older = put(2, "0");
        auto delayed = put(1, "null");
        check(good.valid && older.valid && delayed.valid && older.value == good.value &&
                  delayed.received_us == good.received_us,
              path);
        check(!put(4, "null").valid && !put(3, "1").valid && put(5, "1").valid, path);
    }
    return failures ? 1 : 0;
}
