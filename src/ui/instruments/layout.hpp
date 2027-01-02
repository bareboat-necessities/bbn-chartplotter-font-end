/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once

#include "app/launch.hpp"
#include "app/units.hpp"
#include "vessel_data/api/devices.hpp"

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace helm::dashboard {
using vessel::Q;

enum class Dial { none, speed, course, depth, wind, compass, turn, heel, horizon };

struct Instrument {
    Q key;
    const char* id;
    const char* name;
    const char* label;
    const char* unit; // Of the stored value. scale() has the one to show.
    int decimals;
    Dial dial = Dial::none;
    bool bearing = false;
};

std::span<const Instrument> catalog();
const Instrument& definition(Q key);
Scale scale(Q key);
bool enabled(Q key, const Equipment& equipment);

struct Layout {
    static constexpr size_t maxGauges = 4, maxNumbers = 6;
    std::vector<Q> gauges{Q::SpeedOverGroundKn, Q::ApparentWindKn};
    std::vector<Q> numbers{Q::SpeedOverGroundKn, Q::CourseTrueDeg, Q::DepthTransducerM, Q::ApparentWindKn};

    std::vector<Q> visible(bool numeric, const Equipment&) const;
    static std::optional<Layout> load(const std::filesystem::path&);
    bool save(const std::filesystem::path&) const;
    bool operator==(const Layout&) const = default;
};

struct Editor {
    Layout draft;
    bool numeric{}, changed{};
    std::optional<size_t> picking;
    size_t page{};
    std::string message;
    std::vector<Q>& slots() { return numeric ? draft.numbers : draft.gauges; }
};
} // namespace helm::dashboard
