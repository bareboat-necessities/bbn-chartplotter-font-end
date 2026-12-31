#pragma once
#include "vessel_data/api/preferences.hpp"
namespace helm {
struct ConnectionEditor {
    enum class Page { list, sources, keypad, preview, events };
    Page page{};
    vessel::Preferences draft;
    size_t index{}; // GPSD, Signal K, then local inputs
    bool changed{}, upper{}, testing{};
    std::string message, buffer;
    std::function<void(std::string)> accept;
};
} // namespace helm
