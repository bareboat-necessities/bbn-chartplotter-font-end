#include "vessel_data/api/serial.hpp"
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <stdexcept>
#include <termios.h>
#include <unistd.h>

using namespace helm::vessel;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) throw std::runtime_error(#x);                                                              \
    } while (false)

struct Port {
    int master = posix_openpt(O_RDWR | O_NOCTTY);
    std::string slave;
    Port() {
        CHECK(master >= 0 && !grantpt(master) && !unlockpt(master));
        slave = ptsname(master);
    }
    void unplug() {
        if (master >= 0) ::close(master);
        master = -1;
    }
    ~Port() { unplug(); }
    void send(std::string_view text) const {
        CHECK(write(master, text.data(), text.size()) == ssize_t(text.size()));
    }
    speed_t speed() const {
        termios settings{};
        CHECK(tcgetattr(master, &settings) == 0);
        return cfgetispeed(&settings);
    }
};

template <class Fn> void waitFor(Fn ready) {
    auto end = Clock::now() + 6s;
    while (!ready()) {
        CHECK(Clock::now() < end);
        std::this_thread::sleep_for(10ms);
    }
}

int main() try {
    Port first, second;
    char directory[] = "/tmp/helm-serial-XXXXXX";
    CHECK(mkdtemp(directory));
    const fs::path root(directory);
    struct Cleanup {
        fs::path path;
        ~Cleanup() { fs::remove_all(path); }
    } cleanup{root};
    const auto byId = root / "serial/by-id";
    fs::create_directories(byId);
    const auto link = byId / "usb-Acme_Compass_123-if00-port0";
    fs::create_symlink(first.slave, root / "ttyUSB0");
    fs::create_symlink(second.slave, root / "ttyACM1");
    fs::create_symlink("../../ttyUSB0", link);
    fs::create_symlink("../../missing", byId / "broken");
    fs::create_symlink("../../ttyUSB0", byId / "usb-duplicate");
    const auto ports = serialPorts(root);
    CHECK(ports.size() == 2 && ports.front() == link && ports.back() == root / "ttyACM1");
    CHECK(stablePort((root / "ttyUSB0").string(), root) == link);
    CHECK(stablePort(link.string(), root) == link);
    CHECK(stablePort((root / "ttyACM1").string(), root) == root / "ttyACM1");
    CHECK(stablePort((root / "missing").string(), root) == root / "missing");
    CHECK(portLabel(link.string()) == "Acme Compass 123");

    Input serial{11, Protocol::nmea0183, Transport::serial, link.string(), autoBaud};
    Service service;
    service.start({.endpoint = "off", .inputs = {serial}});
    auto at = [&](int baud, bool scanning) {
        auto snapshot = service.snapshot();
        auto h = snapshot->health(11);
        return h && h->connected && h->scanning == scanning && h->baud == baud;
    };
    waitFor([&] { return at(4800, true); });
    first.send("$HCHDG,091.5,,,003.0,W*00\r\n");
    waitFor([&] { return at(38400, true); });
    CHECK(first.speed() == B38400 && !service.snapshot()->value(Q::HeadingMagneticDeg));
    first.send("$HCHDG,091.5,,,003.0,W*35\r\n");
    waitFor([&] { return at(38400, false); });
    CHECK(service.snapshot()->value(Q::HeadingMagneticDeg) == 91.5);

    // The same physical device returns on a different tty number.
    fs::remove(link);
    fs::create_symlink("../../ttyACM1", link);
    first.unplug();
    waitFor([&] { return at(4800, true); });
    CHECK(second.speed() == B4800 && !service.snapshot()->value(Q::HeadingMagneticDeg));
    second.send("$HCHDG,091.5,,,003.0,W*35\r\n");
    waitFor([&] { return at(4800, false); });
    CHECK(service.snapshot()->value(Q::HeadingMagneticDeg) == 91.5);

    service.start({.endpoint = "off"});
    CHECK(service.test(serial));
    waitFor([&] { return service.probe().open; });
    second.send("noise\r\n");
    waitFor([&] { return second.speed() == B38400; });
    second.send("$HCHDG,091.5,,,003.0,W*35\r\n");
    waitFor([&] { return service.probe().state != ProbeState::testing; });
    CHECK(service.probe().state == ProbeState::received && service.probe().baud == 38400);
    CHECK(!service.snapshot()->value(Q::HeadingMagneticDeg) && second.speed() == B4800);
    CHECK(service.test(serial));
    waitFor([&] { return service.probe().open; });
    service.cancelTest();
    CHECK(service.probe().state == ProbeState::idle);
    service.stop();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
