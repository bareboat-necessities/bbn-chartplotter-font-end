#pragma once
#include "vessel_data/events/mailbox.hpp"
#include "vessel_data/connections/tcp.hpp"
#include <signalk_mini/connector_runtime.hpp>
#ifndef _WIN32
#include <termios.h>
#endif

namespace helm::vessel {
// Owner-thread transport check. Never feed a draft's bytes to navigation.
class Probe {
    Mailbox& box;
    std::unique_ptr<Tcp> tcp;
    evutil_socket_t udp{-1};
    ProbeState listen(const Input&);
    async_event_loop::NativeSerialStream serial;
    ProbeState openSerial(const Input&);
#ifndef _WIN32
    int guard{-1};
    std::optional<termios> saved;
#endif
    Clock::time_point until{};
    uint64_t sequence{};
    ProbeResult result;
    void close();

  public:
    explicit Probe(Mailbox& b) : box(b) {}
    ~Probe() { close(); }
    // Called by the owner while holding the mailbox lock.
    bool pending() const { return sequence != box.probeSequence || box.probe.state == ProbeState::testing; }
    void poll(const Options&);
};
} // namespace helm::vessel
