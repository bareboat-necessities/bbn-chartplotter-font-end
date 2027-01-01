/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once
#include "service.hpp"
#include <filesystem>

namespace helm::vessel {
inline constexpr int autoBaud = 0;
inline constexpr std::array baudRates{4800, 38400, 9600,   115200, 19200, 57600,
                                      1200, 2400,  230400, 460800, 921600};

// Keep the by-id link usable after a hotplug changes its target.
std::vector<std::string> serialPorts(const std::filesystem::path& root = "/dev");
std::string stablePort(const std::string& path, const std::filesystem::path& root = "/dev");
std::string portLabel(const std::string& path);
} // namespace helm::vessel
