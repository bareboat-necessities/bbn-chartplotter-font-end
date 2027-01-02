#include "ui/drawing.hpp"
#include <uwd/controls/button.hpp>
#include <format>

namespace helm {
using namespace uwd;
using pilot::Action;
bool Helm::pilotHeading() const {
    if (!liveSession || model.replay || model.mobActive || model.mark || !model.equipment.compass ||
        !model.gps || model.gps->status != gpsd::Status::valid || !model.gps->fix.headingTrue ||
        !model.readings || !model.position()) return false;
    const auto now = gpsd::Clock::now();
    const auto& snapshot = *model.readings;
    const auto heading = snapshot.heading();
    const auto& sample = snapshot.data[heading.derived ? vessel::Q::HeadingMagneticDeg : vessel::Q::HeadingTrueDeg];
    const auto elapsed = now - snapshot.captured;
    return now < model.gps->expires && heading.trueDegrees && elapsed >= gpsd::Clock::duration::zero() &&
           elapsed + std::chrono::microseconds(sample.age_us(snapshot.data.now_us)) < std::chrono::seconds(2);
}
void Helm::addPilot() {
    const auto r = area.body;
    const float w = std::min(480.f, r.width - 16), h = 350;
    const float x = middle(r).x - w / 2, y = middle(r).y - h / 2;
    ui.add<Illustration>([this](Painter& p, Rect b, const Theme& t) {
        p.box(b, 12, t.panel, t.border, 1);
        auto line = [&](float dy, std::string text, Color ink, float size = 16) {
            p.text(text, {middle(b).x, b.y + dy}, size, ink, Align::center, true, b.width - 12);
        };
        line(25, "Autopilot · " + (steering.selected().empty() ? "Signal K" : steering.protocol()), t.text, 20);
        const auto& state = steering.state;
        if (!state || !state->fresh(pilot::Clock::now())) {
            line(122, "State unknown", t.amber, 20);
            line(158, steering.configured() ? steering.message : "No pilot gateway configured", t.text);
            return;
        }
        if (steering.guiding()) {
            // Pypilot manual, Calibration Instructions. The operator performs
            // each step on the device. This guide never moves the rudder.
            constexpr const char* steps[][3] = {
                {"Accelerometers", "Check calibration on Pypilot.", "If needed, use its six-face procedure."},
                {"Level the sensors", "With the boat level and still,", "press Level on Pypilot and verify."},
                {"Compass", "Follow the manual in safe water.", "Verify the calibration plot and age."},
                {"Heading offset", "Check against a known heading.", "Set offset on Pypilot if needed."},
                {"Rudder feedback (if fitted)", "Check port, center and starboard.", "Verify range on the device."}
            };
            static_assert(std::size(steps) == pilot::Controller::steps);
            const auto i = steering.guideStep();
            const auto& step = steps[i-1];
            line(123, std::format("{}/{} · {}", i, std::size(steps), step[0]), t.amber);
            line(154, step[1], t.text);
            line(179, step[2], t.text);
            return;
        }
        line(119, (state->engaged ? "STEERING · " : "Disengaged · ") + state->state, t.amber, 19);
        line(151, state->mode + (state->degrees ? std::format(" · Target {:.1f}°", *state->degrees) : ""), t.text);
        auto message = steering.message;
        if (message.empty() && !pilotHeading()) message = "Check GNSS and heading";
        if (message.empty() && (!state->supported || state->mode != "compass")) message = "Check mode on pilot";
        if (steering.confirming) message = "Clear to steer? Verify target on pilot";
        line(182, message, t.amber, 14);
    }).set_bounds({x, y, w, h});
    auto button = [&](std::string text, float row, int i, int n, auto action, bool enabled = true) {
        auto& b = ui.add<Button>(text);
        b.set_bounds({x + i*w/n + 5, y + row, w/n - 10, 50});
        b.set_enabled(enabled);
        b.on_tap = [this, action] { action(); pilotChanged = true; };
    };
    auto available = [this](Action cmd) {
        return !steering.pending() && steering.state &&
               steering.state->allows(cmd, pilotHeading(), pilot::Clock::now());
    };
    auto command = [this](Action cmd) { steering.request(cmd, pilotHeading()); };
    button(steering.selected().empty() ? "Select pilot" : steering.selected(), 48, 0, 1,
           [this] { steering.selectNext(); }, steering.selectable() && !steering.confirming);
    if (steering.guiding()) {
        button("Cancel guide", 210, 0, 2, [this] { steering.cancelGuide(); });
        button(steering.guideStep() == pilot::Controller::steps ? "Finish" : "Verified · Next", 210, 1, 2,
               [this] { steering.advanceGuide(); }, steering.canGuide());
        button("Close", 282, 0, 1, [this] { open(Panel::none); });
        return;
    }
    if (steering.confirming) {
        button("Cancel", 210, 0, 2, [this] { steering.confirming = false; });
        button("Confirm engage", 210, 1, 2, [command] { command(Action::engage); }, available(Action::engage));
    } else {
        button("Engage…", 210, 0, 3, [this] { steering.beginEngage(pilotHeading()); }, available(Action::engage));
        button("−1°", 210, 1, 3, [command] { command(Action::port); }, available(Action::port));
        button("+1°", 210, 2, 3, [command] { command(Action::starboard); }, available(Action::starboard));
    }
    const int columns = steering.protocol() == "Pypilot" ? 3 : 2;
    if (columns == 3)
        button("Calibrate…", 282, 1, 3, [this] { steering.advanceGuide(); }, steering.canGuide());
    button("Standby", 282, 0, columns, [command] { command(Action::standby); }, available(Action::standby));
    button("Close", 282, columns - 1, columns, [this] { open(Panel::none); });
}
}
