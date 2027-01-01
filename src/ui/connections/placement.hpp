/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once
#include "vessel_data/api/preferences.hpp"
#include <charconv>
#include <cmath>
#include <format>

namespace helm {
// Keep numeric drafts separate from live data, including during a source change.
struct Placement {
    vessel::GnssReceiver receiver;
    std::string title;
    double length{}, beam{}, scale{1};
    bool warned{};
    struct Distance {
        std::string digits;
        bool negative{};
        std::optional<double> original;
    };
    std::array<Distance, 3> fields{};

    std::string display(double metres) const {
        auto s = std::format("{:.3f}", metres / scale);
        while (s.ends_with('0')) s.pop_back();
        if (s.ends_with('.')) s.pop_back();
        return s;
    }
    void set(size_t i, std::optional<double> metres) {
        auto& field = fields[i];
        field = {};
        if (!metres) return;
        field.negative = *metres < 0;
        double distance = std::abs(*metres);
        if (!i && length > 0) {
            // An external mount can still be measured from the opposite end.
            distance = length / 2 - distance;
            if (distance < 0) {
                field.negative = !field.negative;
                distance = length - distance;
            }
        }
        field.original = distance;
        field.digits = display(distance);
    }
    std::optional<vessel::Antenna> offsets() const {
        vessel::Antenna result;
        std::optional<double>* values[]{&result.forward, &result.starboard, &result.elevation};
        for (size_t i = 0; i < fields.size(); ++i) {
            const auto& [digits, negative, original] = fields[i];
            if (digits.empty()) continue;
            double value{};
            const auto end = digits.data() + digits.size();
            const auto parsed = std::from_chars(digits.data(), end, value, std::chars_format::fixed);
            if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(value) || value < 0) return {};
            value = original && digits == display(*original) ? *original : value * scale;
            if (!i && length > 0) value = length / 2 - value;
            *values[i] = negative ? -value : value;
        }
        if (!result.valid()) return {};
        return result;
    }
    bool outside(const vessel::Antenna& a) const {
        return (length > 0 && std::abs(a.forward.value_or(0)) > length / 2) ||
               (beam > 0 && std::abs(a.starboard.value_or(0)) > beam / 2);
    }
};
} // namespace helm
