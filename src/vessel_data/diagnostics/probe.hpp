#pragma once
#include "vessel_data/events/mailbox.hpp"
#include "vessel_data/connections/tcp.hpp"
#include <signalk_mini/connector_runtime.hpp>

namespace helm::vessel {
// Owner-thread transport check. Never feed a draft's bytes to navigation.
class Probe {
    Mailbox& box;
    std::unique_ptr<Tcp> tcp;
    evutil_socket_t udp{-1};
    ProbeState listen(const Input&);
    async_event_loop::NativeSerialStream serial;
    Clock::time_point until{};
    uint64_t sequence{};
    ProbeResult result;
    void close();

  public:
    explicit Probe(Mailbox& b) : box(b) {}
    ~Probe() { close(); }
    void poll(const Options&);
};
} // namespace helm::vessel
