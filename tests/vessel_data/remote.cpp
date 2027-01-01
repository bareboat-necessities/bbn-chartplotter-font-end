#include "vessel_data/api/preferences.hpp"
#include <cmath>
#include <iostream>
using namespace helm::vessel;
using namespace std::chrono_literals;
int main(int argc, char** argv) {
    if (argc != 2) return 1;
    Preferences profile;
    profile.gpsd = "off";
    profile.remote = argv[1];
    profile.remoteEnabled = true;
    if (!profile.valid()) return 2;
    Service service;
    service.start(profile.options({}, {}));
    auto reader = service.subscribe();
    for (int cycle = 0; cycle < 2; ++cycle) {
        auto end = Clock::now() + 8s;
        for (;;) {
            if (Clock::now() > end) return 3;
            if (auto update = reader.take()) {
                const auto& s = *update->snapshot;
                if (s.value(Q::Position) == 48 + cycle && s.value(Q::DepthTransducerM) == 8.5 &&
                    s.data[Q::Position].source >= 200 && s.status == Status::valid &&
                    std::abs(s.value(Q::HeadingTrueDeg).value_or(-1) - 90) < .001)
                    break;
            }
            std::this_thread::sleep_for(5ms);
        }
        std::cout << "received" << std::endl;
    }
    std::this_thread::sleep_for(250ms);
}
