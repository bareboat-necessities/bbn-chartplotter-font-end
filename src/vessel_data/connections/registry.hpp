/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "gpsd/watch.hpp"

namespace helm::vessel {
void validate(const Options&);
void runConnections(std::stop_token, Model&, const Options&, Mailbox&, const Publish&);
} // namespace helm::vessel
