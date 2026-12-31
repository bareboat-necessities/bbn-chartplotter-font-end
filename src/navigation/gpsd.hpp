#pragma once
#include <chart_api/chart/navigation.hpp>
#include <functional>
#include <string_view>
#include <mutex>
#include <thread>

namespace helm::gpsd {
using Clock = std::chrono::steady_clock;
using Utc = chart_api::chart::UtcTime;
inline constexpr auto lifetime = std::chrono::seconds(5);
enum class Status { searching, noFix, valid, stale, disconnected, ambiguous, disabled };

struct Report {
    Status status = Status::searching;
    chart_api::chart::NavigationState fix{};
    Clock::time_point expires{};
    std::string source{};
    bool expire(Clock::time_point now);
};

// One decoder per connection. A partial TPV for the same epoch may add
// speed or course but cannot extend the original position's lifetime.
class Decoder {
    std::string device;
    Utc watermark{};
    Report last;

  public:
    std::optional<Report> read(std::string_view line, Utc utc, Clock::time_point now);
};

// The worker only publishes snapshots. All SDK and UI work stays on the SDL thread.
class Client {
    std::mutex mutex;
    std::optional<Report> pending;
    std::function<void()> wake;
    std::jthread worker;
    void publish(Report report);
    void run(std::stop_token stop, const std::string &endpoint);
    bool watch(std::stop_token stop, const std::string &endpoint);

  public:
    Client(std::string endpoint, std::function<void()> wake);
    std::optional<Report> take();
};
} // namespace helm::gpsd
