/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "service.hpp"
#include <deque>
namespace helm::vessel {
class Series {
    std::deque<Sample> points;
    uint64_t segment{};

  public:
    void interrupt() { ++segment; }
    void add(Sample, std::chrono::microseconds retention, std::chrono::microseconds interval = {});
    std::optional<Sample> at(std::chrono::microseconds time, std::chrono::microseconds gap, Q) const;
};
} // namespace helm::vessel
