#include "vessel_data/api/preferences.hpp"
#include <fstream>
#include <stdexcept>

using namespace helm::vessel;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) throw std::runtime_error(#x);                                                              \
    } while (false)
int main() {
    auto file = std::filesystem::current_path() / "test-connections.json";
    Preferences config;
    config.device = "/dev/ttyACM0";
    config.inputs.push_back({{11, Protocol::ubx, Transport::tcp, "127.0.0.1", 4950, 75}, true});
#ifdef _WIN32
    constexpr auto device = "COM7";
#else
    constexpr auto device = "/dev/ttyUSB0";
#endif
    config.inputs.push_back({{12, Protocol::nmea0183, Transport::serial, device, 4800}, false});
    CHECK(config.save(file));
    auto saved = Preferences::load(file);
    CHECK(saved && saved->device == config.device && saved->inputs.size() == 2);
    auto options = saved->options("off", {});
    CHECK(options.inputs.size() == 1 && options.inputs[0].priority == 75 && options.endpoint == "off");
    config.inputs[1].input.id = 11;
    CHECK(!config.save(file));
    CHECK(Preferences::load(file)->inputs.size() == 2);
    std::ofstream(file) << R"({"version":9})";
    CHECK(!Preferences::load(file));
    std::ofstream(file) << "{";
    CHECK(!Preferences::load(file));
    std::filesystem::remove(file);
}
