/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "registry.hpp"
#include "decoder.hpp"
#include "baud.hpp"
#include "vessel_data/api/preferences.hpp"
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
        if (c.id <= gpsSource || c.id >= 200 || used[c.id] || c.address.empty() ||
            c.address.size() > (c.transport == Transport::serial ? 320 : 256) ||
            c.address.find('\0') != std::string::npos ||
            (c.transport == Transport::serial ? !Preferences::baud(c.portOrBaud)
                                              : c.portOrBaud <= 0 || c.portOrBaud > 65535))
            throw std::invalid_argument("Invalid or duplicate vessel input");
        used[c.id] = true;
    }
}

namespace {
class Local {
    Model& model;
    const Input& config;
    Health& health;
    Decoder decoder;
    BaudScan scan;
    UdpListenerStream udp;
    UdpSenders peers;
    async_event_loop::NativeSerialStream serial;
    std::unique_ptr<Tcp> tcp;
    Clock::time_point retry{};
    std::chrono::milliseconds delay{250};

    void lost(Time time) {
        tcp.reset();
        serial.close();
        udp.close();
        decoder.disconnect(config.id, micros(time));
        health.baud = 0;
        health.scanning = false;
        health.connected = false;
        health.lastInputUs = health.lastAcceptedUs = health.lastAisUs = 0;
        ++health.errors;
        retry = time.monotonic + delay;
        delay = std::min(30000ms, delay * 2);
    }
    bool open(Time time) {
        switch (config.transport) {
        case Transport::tcp:
            tcp = std::make_unique<Tcp>();
            return tcp->open(config.address + ":" + std::to_string(config.portOrBaud));
        case Transport::udp:
            return udp.open({config.address.c_str(), static_cast<uint16_t>(config.portOrBaud)});
        case Transport::serial:
            health.baud = scan.start(config, time.monotonic);
            health.scanning = scan.scanning;
            return serial.open(config.address.c_str(), health.baud);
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
        if (peer && !peers.touch(id, now, model.selection.longest_freshness(),
                                 [&](ReceiverId old) { decoder.disconnect(old, now); })) {
            model.store.source_overflow();
            return;
        }
        if (peer && config.independentMotion) model.selection.set_independent_motion(id);
        decoder.feed(config, health, data, n, now, peer);
    }

  public:
    Local(Model& m, const Input& c, Health& h, Nmea0183Input<double>& input)
        : model(m), config(c), health(h), decoder(m.store, input) {
        if (config.transport == Transport::udp) peers.reserve();
        model.selection.set_priority(c.id, c.priority);
        model.selection.set_independent_motion(c.id, c.independentMotion);
    }
    void poll(Time time) {
        if (time.monotonic < retry) return;
        if (!health.connected) {
            if (!tcp && !open(time)) return lost(time);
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
                scan.scanning = health.scanning = false;
                health.lastAcceptedUs = health.lastInputUs;
                health.lastPeer = udp.valid() ? udp.sender() : 0;
            }
        }
        if (scan.expired(time.monotonic)) {
            // Never join bytes from different line rates into one message.
            decoder.disconnect(config.id, micros(time));
            health.baud = scan.next(time.monotonic);
            if (!serial.open(config.address.c_str(), health.baud)) return lost(time);
            model.selection.connection(config.id, LinkState::Connected, micros(time));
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
                model.remoteLabels.push_back(remote.label(nextRemote));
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
                box.testRequested.wait(lock, stop, [&] { return probe.pending() || box.journal; });
                if (stop.stop_requested()) break;
            }
            tick();
            std::this_thread::sleep_for(20ms);
        }
}
} // namespace helm::vessel
