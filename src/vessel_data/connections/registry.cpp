#include "registry.hpp"
#include "vessel_data/diagnostics/probe.hpp"
#include "tcp.hpp"
#include <signalk_mini/connector_runtime.hpp>
#ifdef VESSEL_SIGNALK
#include <signalk_mini/signalk_client.hpp>
#endif
#include <algorithm>
#include <stdexcept>
#ifndef _WIN32
#include <poll.h>
#endif

namespace helm::vessel {
using namespace std::chrono_literals;
using namespace signalk_mini;

bool Service::signalKSupported() {
#ifdef VESSEL_SIGNALK
    const auto* curl = curl_version_info(CURLVERSION_NOW);
    if (curl && curl->version_num >= 0x080e00 && (curl->features & CURL_VERSION_ASYNCHDNS)) {
        for (auto p = curl->protocols; p && *p; ++p)
            if (std::string_view(*p) == "ws") return true;
    }
#endif
    return false;
}

void validate(const Options& options) {
    std::array<bool, 256> used{};
    if (options.inputs.size() > 16 || options.recovery < 0ms || options.recovery > 1min)
        throw std::invalid_argument("Invalid vessel input count or recovery interval");
    for (auto& c : options.inputs) {
        if (c.id <= gpsSource || c.id >= 200 || used[c.id] || c.address.empty() || c.address.size() > 256 ||
            c.address.find('\0') != std::string::npos || c.portOrBaud <= 0 ||
            c.portOrBaud > (c.transport == Transport::serial ? 921600 : 65535))
            throw std::invalid_argument("Invalid or duplicate vessel input");
        used[c.id] = true;
    }
}

namespace {
class Local {
    Model& model;
    const Input& config;
    Health& health;
    Nmea0183Input<double>& nmea;
    SeaTalkInput<double> seatalk;
    UbxInput<double> ubx;
    UdpListenerStream udp;
    UdpSenders peers;
    async_event_loop::NativeSerialStream serial;
    std::unique_ptr<Tcp> tcp;
    std::string partial;
    bool skip{};
    Clock::time_point retry{};
    std::chrono::milliseconds delay{250};

    void lost(Time time) {
        tcp.reset();
        serial.close();
        udp.close();
        partial.clear();
        skip = false;
        ubx.reset_stream();
        seatalk.reset_stream();
        nmea.disconnect(config.id, 0, micros(time));
        health.connected = false;
        health.lastInputUs = health.lastAcceptedUs = health.lastAisUs = 0;
        ++health.errors;
        retry = time.monotonic + delay;
        delay = std::min(30000ms, delay * 2);
    }
    bool open() {
        switch (config.transport) {
        case Transport::tcp:
            tcp = std::make_unique<Tcp>();
            return tcp->open(config.address + ":" + std::to_string(config.portOrBaud));
        case Transport::udp:
            return udp.open({config.address.c_str(), static_cast<uint16_t>(config.portOrBaud)});
        case Transport::serial:
            return serial.open(config.address.c_str(), config.portOrBaud);
        }
        return false;
    }
    int receive(uint8_t* data, size_t size) {
        if (tcp) {
            size_t n{};
            auto rc = curl_easy_recv(tcp->easy, data, size, &n);
            if (rc == CURLE_AGAIN) return 0;
            return rc == CURLE_OK && n ? static_cast<int>(n) : -1;
        }
        if (udp.valid()) return udp.read(data, size);
#ifndef _WIN32
        pollfd p{serial.native_fd(), POLLIN, 0};
        if (::poll(&p, 1, 0) > 0 && p.revents & (POLLERR | POLLHUP | POLLNVAL)) return -1;
#endif
        return serial.read(data, size);
    }
    void decode(const uint8_t* data, size_t n, uint64_t now) {
        const auto peer = udp.valid() ? udp.sender() : 0;
        ReceiverId id{config.id, peer};
        if (peer && !peers.touch(id, now, model.selection.longest_freshness(), [&](ReceiverId old) {
                nmea.disconnect(old.source, old.peer, now);
                ubx.disconnect(old);
            })) {
            model.store.source_overflow();
            return;
        }
        if (peer && config.independentMotion) model.selection.set_independent_motion(id);
        if (config.protocol == Protocol::ubx) {
            if (ubx.feed_octets(data, n, id, now)) ++health.messages;
        } else if (config.protocol == Protocol::seatalk) {
            if (peer ? seatalk.feed_datagram(data, n, id, now) : seatalk.feed_octets(data, n, id, now))
                ++health.messages;
        } else {
            // Datagram boundaries terminate lines. A split TCP/serial line
            // stays private to the connection until LF or disconnect.
            for (size_t i = 0; i < n || (peer && i == n); ++i) {
                char c = i < n ? static_cast<char>(data[i]) : '\n';
                if (c == '\n' || c == '\r') {
                    if (!skip && !partial.empty() &&
                        (config.protocol != Protocol::ais || partial.starts_with("!AIVDM,") ||
                         partial.starts_with("!AIVDO,"))) {
                        auto source = serial.valid() ? ship_data_model::SensorSource::serial
                                                     : ship_data_model::SensorSource::tcp;
                        if (nmea.feed_line(partial.c_str(), config.id, now, true, source, peer)) {
                            ++health.messages;
                            if (partial.starts_with("!AIVDM,") || partial.starts_with("!AIVDO,")) {
                                health.lastAisUs=now;
                                health.aisPeer=peer;
                            }
                        } else
                            ++health.errors;
                    }
                    partial.clear();
                    skip = false;
                } else if (!c || partial.size() >= 256) {
                    if (!skip) ++health.errors;
                    skip = true;
                } else if (!skip)
                    partial += c;
            }
        }
    }

  public:
    Local(Model& m, const Input& c, Health& h, Nmea0183Input<double>& decoder)
        : model(m), config(c), health(h), nmea(decoder), seatalk(m.store), ubx(m.store) {
        if (config.transport == Transport::udp) peers.reserve();
        model.selection.set_priority(c.id, c.priority);
        model.selection.set_independent_motion(c.id, c.independentMotion);
    }
    void poll(Time time) {
        if (time.monotonic < retry) return;
        if (!health.connected) {
            if (!tcp && !open()) return lost(time);
            if (tcp) {
                auto result = tcp->poll();
                if (result == CURLE_AGAIN) return;
                if (result != CURLE_OK) return lost(time);
            }
            health.connected = true;
            model.selection.connection(config.id, LinkState::Connected, micros(time));
        }
        for (int i = 0; i < 8; ++i) {
            uint8_t data[8192];
            int n = receive(data, sizeof(data));
            if (n < 0) return lost(time);
            if (!n) break;
            delay = 250ms;
            health.lastInputUs = micros(time);
            health.bytes += n;
            const auto before = health.messages;
            decode(data, n, health.lastInputUs);
            if (health.messages > before) {
                health.lastAcceptedUs = health.lastInputUs;
                health.lastPeer = udp.valid() ? udp.sender() : 0;
            }
        }
    }
};
} // namespace

void runConnections(std::stop_token stop, Model& model, const Options& options, Mailbox& box,
                    const Publish& publish) {
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        model.status = Status::disabled;
        publish(options.clock());
        return;
    }
    struct Cleanup {
        ~Cleanup() { curl_global_cleanup(); }
    } cleanup;
    Probe probe(box);
    applyPreferences(model.selection, options.preferred);
    model.preferredHeading = options.preferred[Device::heading];
    model.selection.set_recovery(
        std::chrono::duration_cast<std::chrono::microseconds>(options.recovery).count());
    Nmea0183Input<double> decoder(model.store);
    std::vector<std::unique_ptr<Local>> local;
    model.connections.reserve(options.inputs.size() + 2);
    if (options.endpoint != "off") {
        model.selection.set_priority(gpsSource, options.gpsPriority);
        model.connections.push_back({.id = gpsSource, .startedUs = micros(options.clock())});
    }
    for (auto& item : options.inputs) {
        auto& h = model.connections.emplace_back(Health{item.id});
        h.startedUs = micros(options.clock());
        h.depthOffsetCm = item.depthOffsetCm;
        h.depthPeer=item.depthPeer;
        local.push_back(std::make_unique<Local>(model, item, h, decoder));
    }
#ifdef VESSEL_SIGNALK
    SignalKInput<double> remote(model.store, 200, 12);
    SourceId nextRemote = 200;
    remote.max_age_us = 5000000;
    remote.future_slack_us = 1000000;
    std::unique_ptr<SignalKClient<double>> client;
    if (!options.signalk.empty()) {
        model.connections.push_back({200});
        const auto& url = options.signalk;
        if ((url.starts_with("http://") || url.starts_with("https://")) && url.size() <= 512 &&
            url.find_first_of("@?#\\\r\n\t ") == std::string::npos && url.find('\0') == std::string::npos)
            client = std::make_unique<SignalKClient<double>>(remote, SignalKEndpoint{.discovery = url});
        else
            model.connections.back().errors = 1;
    }
#else
    if (!options.signalk.empty()) model.connections.push_back({200, false, 0, 1});
#endif

    auto tick = [&] {
        probe.poll(options);
        auto time = options.clock();
        for (auto& connection : local)
            connection->poll(time);
#ifdef VESSEL_SIGNALK
        if (client) {
            client->poll();
            while (nextRemote < 212 && !remote.label(nextRemote).empty()) {
                model.selection.set_priority(nextRemote, options.remotePriority);
                ++nextRemote;
            }
            auto& health = model.connections.back();
            health.connected = client->connected();
            health.errors = client->failures() + remote.rejected();
        }
#endif
        publish(options.clock());
    };
    if (options.endpoint != "off")
        watchGpsd(stop, model, options, publish, tick);
    else
        while (!stop.stop_requested()) {
            if (local.empty() && options.signalk.empty()) {
                std::unique_lock lock(box.mutex);
                box.testRequested.wait(lock, stop, [&] { return probe.pending(); });
                if (stop.stop_requested()) break;
            }
            tick();
            std::this_thread::sleep_for(20ms);
        }
}
} // namespace helm::vessel
