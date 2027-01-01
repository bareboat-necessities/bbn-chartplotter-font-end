/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#pragma once
#include <chart_api/chart/geographic.hpp>
#include <optional>
#include <chrono>
#include <filesystem>
#include <string>

namespace helm::anchor {
using chart_api::chart::GeoPoint;
using Clock = std::chrono::steady_clock;
struct Fix {
    GeoPoint point;
    std::optional<double> accuracy;
    std::string reference;
    bool degraded{};
};
std::optional<Fix> reference(Fix, std::optional<double> forward, std::optional<double> starboard,
                             std::optional<double> trueHeading);
enum class Status { off, gap, noFix, referenceLost, degraded, inside, pending, outside };
struct Guard {
    GeoPoint center;
    int radius;
    std::string reference;
};
class Watch {
  public:
    void restore(std::filesystem::path);
    bool arm(const std::optional<Fix>&, int radius, std::optional<GeoPoint> selected = {});
    bool resize(int radius);
    bool disarm();
    void sample(const std::optional<Fix>&, Clock::time_point);
    const std::optional<Guard>& guard() const { return active; }
    Status status() const { return state; }
    bool breached() const { return outside; }
    bool failed() const { return error; }
    bool gap() const { return interrupted; }
    void reviewed() { interrupted = false; }
    std::optional<double> distance, bearing, accuracy;
    const char* label() const;

  private:
    bool save(std::optional<Guard>);
    std::filesystem::path file;
    std::optional<Guard> active;
    std::optional<Clock::time_point> since, last;
    Status state{};
    bool outside{}, error{}, interrupted{};
};
}
