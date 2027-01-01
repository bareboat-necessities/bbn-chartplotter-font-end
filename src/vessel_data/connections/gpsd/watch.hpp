/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "vessel_data/core/model.hpp"
namespace helm::vessel {
using Publish = std::function<void(Time)>;
// A failed local attempt may fall back to exactly one DNS-SD answer.
using Attempt = std::function<bool(const std::string&)>;
using Discover = std::function<std::vector<std::string>()>;
Status connectGpsd(const std::string& endpoint, const Attempt&, const Discover&);
void watchGpsd(std::stop_token, Model&, const Options&, const Publish&, const std::function<void()>&);
} // namespace helm::vessel
