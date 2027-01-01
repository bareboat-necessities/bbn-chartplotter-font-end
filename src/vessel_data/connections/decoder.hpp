/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once
#include "vessel_data/core/model.hpp"
#include <signalk_mini/nmea0183_input.hpp>
#include <signalk_mini/ubx_input.hpp>
#include <signalk_mini/seatalk_input.hpp>

namespace helm::vessel {
// A live receiver and an isolated baud test use the same frame acceptance rules.
class Decoder {
    signalk_mini::Nmea0183Input<double>& nmea;
    signalk_mini::SeaTalkInput<double> seatalk;
    signalk_mini::UbxInput<double> ubx;
    std::string partial;
    bool skip{};

  public:
    Decoder(Store& store, signalk_mini::Nmea0183Input<double>& input)
        : nmea(input), seatalk(store), ubx(store) {}
    void disconnect(signalk_mini::ReceiverId id, uint64_t now) {
        partial.clear();
        skip = false;
        if (id.peer)
            ubx.disconnect(id);
        else {
            ubx.reset_stream();
            seatalk.reset_stream();
        }
        nmea.disconnect(id.source, id.peer, now);
    }
    void feed(const Input& config, Health& health, const uint8_t* data, size_t n, uint64_t now,
              uint64_t peer = 0) {
        const auto protocol = config.protocol;
        const bool serial = config.transport == Transport::serial;
        signalk_mini::ReceiverId id{config.id, peer};
        if (protocol == Protocol::ubx) {
            if (ubx.feed_octets(data, n, id, now)) ++health.messages;
        } else if (protocol == Protocol::seatalk) {
            if (peer ? seatalk.feed_datagram(data, n, id, now) : seatalk.feed_octets(data, n, id, now))
                ++health.messages;
        } else {
            // Datagram boundaries terminate lines. A split TCP/serial line
            // stays private to the connection until LF or disconnect.
            for (size_t i = 0; i < n || (peer && i == n); ++i) {
                char c = i < n ? static_cast<char>(data[i]) : '\n';
                if (c == '\n' || c == '\r') {
                    if (!skip && !partial.empty() &&
                        (protocol != Protocol::ais || partial.starts_with("!AIVDM,") ||
                         partial.starts_with("!AIVDO,"))) {
                        auto source = serial ? ship_data_model::SensorSource::serial
                                             : ship_data_model::SensorSource::tcp;
                        if (nmea.feed_line(partial.c_str(), id.source, now, true, source, peer)) {
                            ++health.messages;
                            if (partial.starts_with("!AIVDM,") || partial.starts_with("!AIVDO,")) {
                                health.lastAisUs = now;
                                health.aisPeer = peer;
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
};
} // namespace helm::vessel
