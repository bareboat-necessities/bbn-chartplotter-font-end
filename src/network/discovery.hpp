/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include <functional>
#include <string>
#include <vector>

namespace helm::network {
// Return IPv4 host:port pairs for local DNS-SD services.
std::vector<std::string> discover(const char *type, const std::function<bool()> &cancelled);
} // namespace helm::network
