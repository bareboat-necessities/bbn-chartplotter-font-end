/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once
#include "vessel_data/api/serial.hpp"
#include <algorithm>

namespace helm::vessel {
// The connection worker advances one candidate at a time without sleeping.
// Use the preferred rate for the protocol first, then visit each other rate once.
struct BaudScan {
    static constexpr std::chrono::milliseconds window{1800};
    std::array<int, baudRates.size()> rates{};
    size_t index{};
    Clock::time_point until{};
    bool scanning{};

    int start(const Input& input, Clock::time_point now) {
        index = 0;
        scanning = input.portOrBaud == autoBaud;
        if (!scanning) return input.portOrBaud;
        rates = baudRates;
        auto first = input.protocol == Protocol::ais ? 38400 : input.protocol == Protocol::ubx ? 9600 : 4800;
        std::swap(rates[0], *std::ranges::find(rates, first));
        until = now + window;
        return rates[0];
    }
    bool expired(Clock::time_point now) const { return scanning && now >= until; }
    int next(Clock::time_point now) {
        index = (index + 1) % baudRates.size();
        until = now + window;
        return rates[index];
    }
};
} // namespace helm::vessel
