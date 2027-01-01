#include "probe.hpp"
#include <algorithm>
#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace helm::vessel {
using namespace std::chrono_literals;
namespace {
bool samePort(const std::string& a, const std::string& b) {
    if (a == b) return true;
#ifdef _WIN32
    // Profiles use COM followed by decimal digits. Compare port numbers
    // even if one spelling contains leading zeroes.
    auto port = [](std::string_view name) {
        if (name.starts_with(R"(\\.\)")) name.remove_prefix(4);
        if (name.size() > 3 && (name.substr(0, 3) == "COM" || name.substr(0, 3) == "com")) {
            name.remove_prefix(3);
            while (name.size() > 1 && name.front() == '0')
                name.remove_prefix(1);
        }
        return name;
    };
    return port(a) == port(b);
#else
    // stat follows /dev/serial/by-id links. Compare device numbers so
    // different nodes for the same character device are also covered.
    struct stat left{}, right{};
    return ::stat(a.c_str(), &left) == 0 && ::stat(b.c_str(), &right) == 0 && S_ISCHR(left.st_mode) &&
           S_ISCHR(right.st_mode) && left.st_rdev == right.st_rdev;
#endif
}
} // namespace
void Probe::close() {
    tcp.reset();
    serial.close();
    udp.close();
}
void Probe::poll(const Options& options) {
    std::optional<Input> request;
    {
        std::lock_guard lock(box.mutex);
        if (sequence != box.probeSequence) {
            sequence = box.probeSequence;
            request = box.request;
        } else if (result.state != ProbeState::testing)
            return;
    }
    const auto now = Clock::now();
    if (request) {
        close();
        result = {ProbeState::testing};
        until = now + 5s;
        auto& c = *request;
        bool busy = std::ranges::any_of(options.inputs, [&](const Input& live) {
            if (live.transport != c.transport) return false;
            if (c.transport == Transport::serial) return samePort(c.address, live.address);
            return c.transport == Transport::udp && c.portOrBaud == live.portOrBaud;
        });
        if (busy)
            result.state = ProbeState::busy;
        else if (c.transport == Transport::tcp) {
            tcp = std::make_unique<Tcp>();
            if (!tcp->open(c.address + ":" + std::to_string(c.portOrBaud))) result.state = ProbeState::failed;
        } else if (c.transport == Transport::udp) {
            if (!udp.open({c.address.c_str(), static_cast<uint16_t>(c.portOrBaud)}))
                result.state = ProbeState::failed;
        } else if (!serial.open(c.address.c_str(), c.portOrBaud))
            result.state = ProbeState::failed;
    }
    if (result.state == ProbeState::testing) {
        uint8_t data[4096];
        int bytes = 0;
        if (tcp) {
            auto rc = tcp->poll();
            if (rc == CURLE_OK) {
                result.open = true;
                size_t n{};
                rc = curl_easy_recv(tcp->easy, data, sizeof data, &n);
                if (rc == CURLE_OK) bytes = n ? static_cast<int>(n) : -1;
            }
            if (rc != CURLE_OK && rc != CURLE_AGAIN) bytes = -1;
        } else {
            result.open = true;
            bytes = udp.valid() ? udp.read(data, sizeof data) : serial.read(data, sizeof data);
        }
        if (bytes > 0) result.bytes += bytes;
        if (now >= until || bytes < 0)
            result.state = result.bytes                ? ProbeState::received
                           : bytes < 0 || !result.open ? ProbeState::failed
                                                       : ProbeState::silent;
    }
    if (result.state != ProbeState::testing) close();
    std::lock_guard lock(box.mutex);
    if (sequence == box.probeSequence) box.probe = result;
}
} // namespace helm::vessel
