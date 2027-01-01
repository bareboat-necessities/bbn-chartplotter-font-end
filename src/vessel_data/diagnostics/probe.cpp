/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "probe.hpp"
#include <algorithm>
#ifndef _WIN32
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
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
    trial.reset();
    tcp.reset();
    serial.close();
#ifndef _WIN32
    if (guard >= 0) {
        if (saved) tcsetattr(guard, TCSANOW, &*saved);
        saved.reset();
        ::close(guard);
        guard = -1;
    }
#endif
    if (udp >= 0) evutil_closesocket(udp);
    udp = -1;
}
ProbeState Probe::openSerial(const Input& input) {
#ifdef _WIN32
    if (serial.open(input.address.c_str(), input.portOrBaud)) return ProbeState::testing;
    auto error = GetLastError();
    return error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED ? ProbeState::busy
                                                                            : ProbeState::failed;
#else
    // Check ownership before the native stream can change the baud rate.
    // Hold the lock until the original terminal settings have been restored.
    guard = ::open(input.address.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (guard < 0) return errno == EBUSY ? ProbeState::busy : ProbeState::failed;
    if (flock(guard, LOCK_EX | LOCK_NB) != 0)
        return errno == EWOULDBLOCK ? ProbeState::busy : ProbeState::failed;
    termios previous{};
    if (tcgetattr(guard, &previous) != 0) return ProbeState::failed;
    saved = previous;
    // Reopen the same device even if a by-id symlink changes during hotplug.
    auto path = "/proc/self/fd/" + std::to_string(guard);
    return serial.open(path.c_str(), input.portOrBaud) ? ProbeState::testing : ProbeState::failed;
#endif
}
// Live listeners allow sharing. A diagnostic must never become a second
// consumer of an occupied port, including one outside this service.
ProbeState Probe::listen(const Input& input) {
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(static_cast<uint16_t>(input.portOrBaud));
    if (inet_pton(AF_INET, input.address.c_str(), &local.sin_addr) != 1) return ProbeState::failed;
    udp = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (udp < 0 || evutil_make_socket_nonblocking(udp) != 0) return ProbeState::failed;
#ifdef _WIN32
    int exclusive = 1;
    if (setsockopt(udp, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive),
                   sizeof exclusive))
        return ProbeState::failed;
#endif
    if (::bind(udp, reinterpret_cast<sockaddr*>(&local), sizeof local) == 0) return ProbeState::testing;
#ifdef _WIN32
    auto error = EVUTIL_SOCKET_ERROR();
    return error == WSAEADDRINUSE || error == WSAEACCES ? ProbeState::busy : ProbeState::failed;
#else
    return errno == EADDRINUSE ? ProbeState::busy : ProbeState::failed;
#endif
}
void Probe::poll(const Options& options) {
    std::optional<Input> request;
    std::shared_ptr<const Snapshot> snapshot;
    {
        std::lock_guard lock(box.mutex);
        if (sequence != box.probeSequence) {
            sequence = box.probeSequence;
            request = box.request;
            snapshot = box.current;
            if (!request) {
                close();
                result = {};
                return;
            }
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
        if (c.transport == Transport::serial && options.endpoint != "off")
            busy |= (!options.device.empty() && samePort(c.address, options.device)) ||
                    (snapshot && !snapshot->device.empty() && samePort(c.address, snapshot->device));
        if (busy)
            result.state = ProbeState::busy;
        else if (c.transport == Transport::tcp) {
            tcp = std::make_unique<Tcp>();
            if (!tcp->open(c.address + ":" + std::to_string(c.portOrBaud))) result.state = ProbeState::failed;
        } else if (c.transport == Transport::udp) {
            result.state = listen(c);
        } else {
            if (c.portOrBaud == autoBaud) {
                trial = std::make_unique<Trial>();
                c.portOrBaud = trial->scan.start(c, now);
                trial->input = c;
            }
            result.state = openSerial(c);
#ifndef _WIN32
            // Keep subsequent candidates on the guarded device.
            if (trial) trial->input.address = "/proc/self/fd/" + std::to_string(guard);
#endif
        }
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
            if (udp >= 0) {
                bytes = static_cast<int>(::recv(udp, reinterpret_cast<char*>(data), sizeof data, 0));
                if (bytes < 0 && async_event_loop::socket_retryable()) bytes = 0;
            } else
                bytes = serial.read(data, sizeof data);
        }
        if (bytes > 0) result.bytes += bytes;
        if (trial) {
            if (bytes > 0)
                trial->decoder.feed(
                    trial->input, trial->health, data, bytes,
                    std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count());
            auto& scan = trial->scan;
            if (trial->health.messages) {
                result.state = ProbeState::received;
            } else if (bytes < 0)
                result.state = ProbeState::failed;
            else if (scan.expired(now)) {
                if (scan.index + 1 == baudRates.size())
                    result.state = ProbeState::noBaud;
                else {
                    trial->decoder.disconnect(trial->input.id, 0);
                    trial->input.portOrBaud = scan.next(now);
                    if (!serial.open(trial->input.address.c_str(), trial->input.portOrBaud))
                        result.state = ProbeState::failed;
                }
            }
            if (result.state == ProbeState::testing || result.state == ProbeState::received)
                result.baud = trial->input.portOrBaud;
        } else if (now >= until || bytes < 0)
            result.state = result.bytes                ? ProbeState::received
                           : bytes < 0 || !result.open ? ProbeState::failed
                                                       : ProbeState::silent;
    }
    if (result.state != ProbeState::testing) close();
    std::lock_guard lock(box.mutex);
    if (sequence == box.probeSequence) box.probe = result;
}
} // namespace helm::vessel
