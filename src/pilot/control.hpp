#pragma once
#include <chrono>
#include <future>
#include <optional>
#include <string>
#include <vector>

namespace helm::pilot {
using Clock = std::chrono::steady_clock;
enum class Action { read, engage, standby, port, starboard };
struct Status {
    std::string state, mode;
    bool engaged{}, supported{};
    std::optional<double> degrees;
    Clock::time_point received;
    bool fresh(Clock::time_point now) const;
    bool allows(Action, bool heading, Clock::time_point now) const;
};
struct Response {
    std::optional<Status> state;
    std::string message;
};
class Controller {
    std::string server;
    struct Device { std::string id, protocol; };
    std::vector<Device> ids;
    size_t step{};
    size_t index{};
    std::future<Response> operation;
    Clock::time_point next{}, confirmUntil{};
    Action action = Action::read;
    bool locked{};
    void start(Action);
public:
    std::optional<Status> state;
    std::string message;
    bool confirming{};
    Controller();
    Controller(std::string root, std::string devices);
    std::string selected() const { return index ? ids[index - 1].id : ""; }
    std::string protocol() const { return index ? ids[index - 1].protocol : ""; }
    bool guiding() const { return step != 0; }
    size_t guideStep() const { return step; }
    bool canGuide() const;
    bool advanceGuide();
    void cancelGuide() { step = 0; }
    static constexpr size_t steps = 5;
    bool configured() const { return !ids.empty(); }
    bool pending() const { return operation.valid(); }
    bool selectable() const { return configured() && !locked && !pending() && !guiding(); }
    bool selectNext();
    bool update();
    bool beginEngage(bool heading);
    bool request(Action, bool heading);
};
}
