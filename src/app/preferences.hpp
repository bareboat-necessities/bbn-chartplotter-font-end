/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once
#include "app/units.hpp"
#include <filesystem>
#include <nlohmann/json_fwd.hpp>

namespace helm {
// Units as the setup profile writes them. Other BBN programs read them too.
Units readUnits(const nlohmann::json&);
void writeUnits(nlohmann::json&, const Units&);

// What the helm keeps for itself, beside the display mode.
struct HelmSettings {
    double symbolScale = 1;
    std::optional<Units> units; // Only without a setup profile.
    static HelmSettings load(const std::filesystem::path&); // Defaults for a missing or broken file.
    bool save(const std::filesystem::path&) const;
};
} // namespace helm
