/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/
#pragma once
#include "traffic/encounter.hpp"
#include <array>
#include <filesystem>
#include <string>

namespace helm::alarms {
// Keep preferences and command-line values in the units shown at the helm.
struct Limits {
    enum Field { close, cpa, tcpa, depth, count };
    struct Definition {
        const char *option, *key, *label, *unit;
        double maximum;
    };
    static constexpr Definition fields[]{
        {"--close-nm", "closeNm", "Immediate proximity", "NM", 20},
        {"--cpa-nm", "cpaNm", "CPA", "NM", 20},
        {"--tcpa-minutes", "tcpaMinutes", "TCPA", "min", 60},
        {"--shallow-metres", "shallowMetres", "Shallow depth", "m", 1000}
    };
    using Overrides = std::array<std::optional<double>, count>;
    std::array<double, count> values{0.1, 0.5, 15, 0};
    static std::optional<double> parse(size_t index, std::string_view);
    static std::optional<Limits> load(const std::filesystem::path&);
    bool save(const std::filesystem::path&) const;
    Limits effective(const Overrides&) const;
    traffic::Limits encounters() const;
};

struct LimitEditor {
    Limits saved, draft;
    Limits::Overrides overrides;
    std::filesystem::path file;
    size_t field{};
    std::string input, error;
    bool corrupt{};
};
}
