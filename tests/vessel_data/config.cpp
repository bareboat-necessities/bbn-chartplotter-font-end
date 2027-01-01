#include "vessel_data/api/preferences.hpp"
#include <fstream>
#include "vessel_data/connections/baud.hpp"
#include <set>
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
    config.inputs.front().input.depthOffsetCm = -150;
    CHECK(config.save(file));
    auto saved = Preferences::load(file);
    CHECK(saved && saved->device == config.device && saved->inputs.size() == 2);
    CHECK(saved->receiverName(2).starts_with("UBX GPS"));
    saved->inputs[0].name = saved->inputs[1].name = "Helm";
    saved->gpsName = "Cabin GPS";
    CHECK(saved->receiverName(2) == "Helm (1)" && saved->receiverName(3) == "Helm (2)");
    CHECK(saved->save(file));
    saved = Preferences::load(file);
    CHECK(saved && saved->receiverName(0) == "Cabin GPS" && saved->inputs[1].input.id == 12);
    CHECK(!saved->inputs[1].enabled && saved->inputs[1].name == "Helm");
    CHECK(Preferences::server("boat.local:2947") && Preferences::server("[::1]:2947"));
    CHECK(!Preferences::server("gps:0") && !Preferences::server("gps:65536") &&
          !Preferences::server("gps:2e3"));
    CHECK(!Preferences::host("192.168.1.300", true) && Preferences::host("0.0.0.0", true));
    CHECK(!Preferences::baud(12345) && Preferences::baud(38400));
    auto serial = *saved;
    auto& cable = serial.inputs[1].input;
    cable.portOrBaud = autoBaud;
#ifndef _WIN32
    cable.address = "/dev/serial/by-id/usb-Acme_Compass_123-if00-port0";
#endif
    CHECK(serial.save(file));
    CHECK(Preferences::load(file)->inputs[1].input == cable);
    for (auto protocol : {Protocol::ais, Protocol::ubx, Protocol::seatalk, Protocol::nmea0183}) {
        auto input = cable;
        input.protocol = protocol;
        BaudScan scan;
        auto tick = Clock::time_point{};
        int first = scan.start(input, tick);
        CHECK(first == (protocol == Protocol::ais ? 38400 : protocol == Protocol::ubx ? 9600 : 4800));
        std::set<int> rates{first};
        for (size_t i = 1; i < baudRates.size(); ++i) {
            CHECK(!scan.expired(tick));
            tick += BaudScan::window;
            CHECK(scan.expired(tick));
            int rate = scan.next(tick);
            CHECK(Preferences::baud(rate) && rates.insert(rate).second);
        }
        CHECK(scan.next(tick + BaudScan::window) == first);
        input.portOrBaud = 115200;
        CHECK(scan.start(input, tick) == 115200 && !scan.expired(tick + BaudScan::window));
    }
    serial.inputs[0].input.portOrBaud = 0;
    CHECK(!serial.valid());
    serial.inputs[0].input.transport = Transport::udp;
    CHECK(!serial.valid());
    CHECK(saved->save(file));
    CHECK(!saved->save(file / "does-not-exist") && Preferences::load(file)->gpsName == "Cabin GPS");
    // Physical receivers stay distinct across names, priorities and restarts.
    {
        auto receivers = *saved;
        receivers.inputs.push_back({{13, Protocol::nmea0183, Transport::udp, "0.0.0.0", 10110}, true});
        receivers.inputs.push_back({{14, Protocol::ais, Transport::tcp, "localhost", 10111}, true});
        receivers.remote = "http://localhost:3000";
        Snapshot view;
        auto& pos = view.data.selected[signalk_mini::index_of(Q::Position)];
        pos.valid = true;
        pos.source = 11;
        Antenna a{1.125, -0.3, 0.}, b{-2., 0., {}};
        receivers.antennas[positionReceiver(view)] = a;
        pos.source = 12;
        receivers.antennas[positionReceiver(view)] = b;
        pos.source = 13;
        pos.peer = 42;
        receivers.antennas[positionReceiver(view)] = a;
        pos.peer = 43;
        CHECK(receivers.antenna(positionReceiver(view)) == Antenna{});
        receivers.antennas[positionReceiver(view)] = b;
        pos.source = gpsSource;
        pos.peer = 1;
        view.endpoint = "127.0.0.1:2947";
        view.device = "/dev/ttyACM1";
        receivers.antennas[positionReceiver(view)] = a;
        CHECK(receivers.antenna(gpsdReceiver("127.0.0.1", "/dev/ttyACM1")) == a);
        CHECK(!gpsdReceiver("localhost", "tcp://user:secret@host").connection);
        view.device = "/dev/ttyACM2";
        CHECK(receivers.antenna(positionReceiver(view)) == Antenna{});
        view.device = "/dev/ttyACM1";
        view.endpoint = "other:2947";
        CHECK(receivers.antenna(positionReceiver(view)) == Antenna{});
        pos.source = 205;
        pos.peer = 0;
        view.positionFeed = "roof";
        receivers.antennas[positionReceiver(view)] = b;
        view.positionFeed = "stern";
        CHECK(receivers.antenna(positionReceiver(view)) == Antenna{});
        pos.source = 201;
        view.positionFeed = "roof";
        CHECK(receivers.antenna(positionReceiver(view)) == b);
        view.mode = Mode::replay;
        CHECK(!positionReceiver(view).connection);
        view.mode = Mode::demo;
        CHECK(!positionReceiver(view).connection);
        view.mode = Mode::live;
        pos.valid = false;
        CHECK(!positionReceiver(view).connection);
        CHECK(receivers.save(file));
        auto loaded = Preferences::load(file);
        CHECK(loaded && loaded->antennas == receivers.antennas);
        std::swap(loaded->inputs[0], loaded->inputs[1]);
        loaded->inputs[0].name = "renamed";
        CHECK(loaded->antenna({11}) == a && loaded->antenna({12}) == b);
        loaded->forgetAntennas(13);
        CHECK(loaded->antennas.size() == 4 && loaded->antenna({13, "42"}) == Antenna{});
        loaded->antennas[{14}] = a;
        CHECK(!loaded->save(file));
        loaded->forgetAntennas(14);
        loaded->antennas[{11}].forward.reset();
        CHECK(!loaded->save(file));
        loaded->antennas[{11}] = {{}, {}, std::numeric_limits<double>::infinity()};
        CHECK(!loaded->save(file));
        CHECK(Preferences::load(file)->antennas == receivers.antennas);
        CHECK(saved->save(file));
    }
    auto options = saved->options("off", {});
    CHECK(options.inputs.size() == 1 && options.inputs[0].priority == 75 && options.endpoint == "off");
    Snapshot s;
    auto& depth = s.data.selected[signalk_mini::index_of(Q::DepthTransducerM)];
    depth.valid = true;
    depth.value = 8.5;
    depth.source = 11;
    s.connections.push_back({.id = 11, .depthOffsetCm = options.inputs[0].depthOffsetCm});
    CHECK(s.depth() == 7.0 && s.value(Q::DepthTransducerM) == 8.5);
    depth.source = 12;
    CHECK(s.depth() == 8.5);
    s.connections.push_back({.id = 12, .depthOffsetCm = 50});
    CHECK(s.depth() == 9);
    auto calibrated = config;
    depth.source = 11;
    depth.peer = 42;
    depth.value = 5;
    CHECK(!calibrated.calibrate({11, 43}, -80, s));
    CHECK(calibrated.calibrate({11, 42}, -80, s));
    CHECK(calibrated.save(file));
    auto sensor = Preferences::load(file)->inputs[0].input;
    CHECK(sensor.depthPeer == 42 && sensor.depthOffsetCm == -80);
    s.connections[0].depthPeer = sensor.depthPeer;
    s.connections[0].depthOffsetCm = sensor.depthOffsetCm;
    auto& wire = s.data.selected[signalk_mini::index_of(Q::DepthKeelM)];
    wire.valid = true;
    wire.value = 3.5;
    CHECK(s.depth() == 4.2 && s.value(Q::DepthTransducerM) == 5);
    depth.peer = 43;
    CHECK(s.depth() == 5 && !calibrated.calibrate({11, 43}, 100, s));
    auto reset = calibrated;
    CHECK(!reset.calibrate({11, 42}, 0, s));
    depth.valid = false;
    CHECK(!reset.calibrate({11, 43}, 0, s));
    depth.valid = true;
    CHECK(reset.calibrate({11, 43}, 0, s));
    CHECK(Preferences::load(file)->inputs[0].input.depthPeer == 42);
    CHECK(reset.save(file));
    auto cleared = Preferences::load(file)->inputs[0].input;
    CHECK(!cleared.depthPeer && cleared.depthOffsetCm == 0);
    depth.peer = 42;
    CHECK(calibrated.calibrate({11, 42}, 100, s));
    s.connections[0].depthOffsetCm = calibrated.inputs[0].input.depthOffsetCm;
    CHECK(s.depth() == 6);
    CHECK(calibrated.calibrate({11, 42}, 0, s) && !calibrated.inputs[0].input.depthPeer);
    depth.value = 0;
    s.connections[0].depthOffsetCm = 0;
    CHECK(s.depth() == 0);
    depth.valid = false;
    CHECK(!calibrated.calibrate({11, 42}, -80, s));
    calibrated.inputs[1].enabled = true;
    CHECK(!calibrated.prefer(12, Device::gnss, s));
    s.candidates.push_back({12});
    auto& fields = s.candidates.back().quantities;
    fields.set(signalk_mini::index_of(Q::SpeedOverGroundKn));
    CHECK(!calibrated.prefer(12, Device::gnss, s));
    fields.set(signalk_mini::index_of(Q::Position));
    calibrated.inputs[0].input.priority = 1000;
    CHECK(calibrated.prefer(12, Device::gnss, s));
    CHECK(calibrated.inputs[1].input.priority == 0 && calibrated.inputs[0].input.priority == 1000);
    CHECK(!calibrated.prefer(12, Device::heading, s));
    fields.set(signalk_mini::index_of(Q::PitchDeg));
    CHECK(calibrated.prefer(12, Device::heading, s));
    CHECK(!calibrated.prefer(12, Device::wind, s));
    CHECK(!calibrated.prefer(12, Device::ais, s));
    CHECK(!calibrated.prefer(12, Device::autopilot, s));
    CHECK(calibrated.save(file));
    auto prefs = Preferences::load(file);
    CHECK(prefs && prefs->options({}, {}).preferred == calibrated.preferred);
    CHECK(prefs->preferred[Device::gnss] == 12 && prefs->preferred[Device::heading] == 12);
    CHECK(prefs->preferred[Device::depth] == 0 && prefs->preferred[Device::speed] == 0);
    CHECK(prefs->prefer(0, Device::gnss, s));
    CHECK(prefs->preferred[Device::gnss] == 0 && prefs->preferred[Device::heading] == 12);
    prefs->inputs.pop_back();
    CHECK(!prefs->valid());
    prefs->preferred.forget(12);
    CHECK(prefs->valid());
    s.mode = Mode::replay;
    CHECK(!calibrated.prefer(12, Device::gnss, s));
    auto invalid = calibrated;
    invalid.preferred.ids[size_t(Device::depth)] = 11; // UBX is not a depth source.
    CHECK(!invalid.valid());
    std::ifstream in(file);
    std::string json((std::istreambuf_iterator<char>(in)), {});
    in.close();
    json.replace(json.find("\"version\": 2"), 12, "\"version\": 1");
    std::ofstream(file) << json;
    CHECK(!Preferences::load(file));
    CHECK(!s.depth());
    config.inputs[1].enabled = true;
    config.remote = "http://127.0.0.1:3000/signalk";
    CHECK(config.options({}, {}).signalk.empty());
    config.remoteEnabled = true;
    config.gpsPriority = 100;
    config.remotePriority = 25;
    CHECK(config.save(file));
    auto hybrid = Preferences::load(file)->options("off", {});
    CHECK(hybrid.signalk == config.remote && hybrid.inputs.size() == 2);
    CHECK(hybrid.gpsPriority == 100 && hybrid.remotePriority == 25);
    CHECK(hybrid.inputs[1].protocol == Protocol::nmea0183);
    config.remote = "https://user:secret@example.invalid/signalk";
    CHECK(!config.save(file));
    config.remote.clear();
    config.remoteEnabled = false;
    config.inputs[1].input.id = 11;
    CHECK(!config.save(file));
    CHECK(Preferences::load(file)->inputs.size() == 2);
    std::ofstream(file) << R"({"version":9})";
    CHECK(!Preferences::load(file));
    std::ofstream(file) << "{";
    CHECK(!Preferences::load(file));
    std::filesystem::remove(file);
}
