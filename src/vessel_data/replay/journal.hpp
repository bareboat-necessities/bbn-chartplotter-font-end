/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "vessel_data/api/service.hpp"
#include <cstdio>
#include <istream>
namespace helm::vessel {
struct Frame {
    std::chrono::microseconds offset{};
    Time time;
    Snapshot view;
    std::vector<Event> events;
    TrafficUpdate traffic;
};
inline constexpr uint64_t maxFile = 64ull << 20;
class Recorder {
    struct Close {
        void operator()(std::FILE* f) const { std::fclose(f); }
    };
    std::unique_ptr<std::FILE, Close> file;
    std::optional<Clock::time_point> start;
    uint64_t remaining, committed{}, events{}, targets{};

  public:
    Recorder(const std::filesystem::path&, uint64_t);
    using Write = decltype(&std::fwrite);
    bool append(const Mailbox&, Time, Write = std::fwrite);
};
std::optional<Frame> readFrame(std::istream&);
void play(std::stop_token, Mailbox&, const Options&, const std::function<void()>&);
} // namespace helm::vessel
