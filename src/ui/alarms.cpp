/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "ui/drawing.hpp"
#include <uwd/controls/button.hpp>
#include <format>

namespace helm {
using namespace uwd;
using namespace alarms;

void Helm::addAlarms() {
    const auto r = area.body;
    const float width = std::min(560.f, r.width - 12);
    const float x = middle(r).x - width / 2, y = middle(r).y - 158;
    auto button = [&](std::string label, float row, int i, int count, auto action) {
        auto& control = ui.add<Button>(label);
        control.set_bounds({x + i * width / count + 2, y + row, width / count - 4, 48});
        control.on_tap = [this, action] { action(); ui.invalidate(); };
    };
    ui.add<Illustration>([this](Painter& p, Rect b, const Theme& t) {
        p.box(b, 10, t.panel, t.border, 1);
        auto text = [&](std::string message, float dy, Color color, float size = 15) {
            p.text(message, {middle(b).x, b.y + dy}, size, color, Align::center, true, b.width - 12);
        };
        const auto current = alarmService.list();
        const auto& history = alarmService.history();
        const auto count = alarmHistory ? history.size() : current.size();
        alarmIndex = std::min(alarmIndex, count ? count - 1 : 0);
        alarmShown.reset();
        auto title = alarmHistory ? "History" : "Alarms";
        text(std::format("{}  {} / {}  ·  {}", title, count ? alarmIndex + 1 : 0, count,
                         alarmService.soundFailed() ? "Sound failed" : liveSession ? "Live" :
                         model.replay ? "Replay" : "Demo"), 19, alarmService.soundFailed() ? t.red : t.blue, 18);
        if (count) {
            const auto& e = alarmHistory ? history[history.size() - alarmIndex - 1] : current[alarmIndex];
            if (!alarmHistory) alarmShown = e;
            const auto level = e.event.severity;
            const auto state = e.event.status == Status::resolved ? "Resolved" :
                               e.event.status == Status::unavailable ? "Unavailable" : "Active";
            text(e.event.message, 53, level >= Severity::danger ? t.red : t.amber, 17);
            text(e.event.key.source, 82, t.text);
            const auto age = std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - e.changed);
            const auto priority = level == Severity::emergency ? "Emergency" : level == Severity::danger ? "Danger" :
                                  level == Severity::warning ? "Warning" : "Notice";
            text(std::format("{} · {}{} · {} s ago", priority, state,
                    e.acknowledged ? " · Ack" : e.silenced ? " · Silent" : "", age.count()), 109, t.text, 14);
        } else text(alarmHistory ? "No events" : "No active alarms", 68, t.text, 18);
        text(shallowMetres > 0 ? std::format("Shallow ≤ {:.1f} m · transducer {:+.2f} m", shallowMetres,
             model.readings ? model.readings->depthOffsetCm() / 100. : 0.) : "Shallow alarm off", 143, t.muted, 14);
    }).set_bounds({x, y, width, 320});
    button("Previous", 162, 0, 3, [this] { if (alarmIndex) --alarmIndex; });
    button("Next", 162, 1, 3, [this] { ++alarmIndex; });
    button("History / List", 162, 2, 3, [this] { alarmHistory = !alarmHistory; alarmIndex = 0; });
    button("Silence all", 214, 0, 2, [this] { alarmService.silence(); });
    button("Acknowledge", 214, 1, 2, [this] {
        if (!alarmShown || alarmHistory) return;
        for (const auto& e : alarmService.list())
            if (e.event.key == alarmShown->event.key && e.changed == alarmShown->changed)
                alarmService.acknowledge(e.event.key);
    });
    button("Test sound", 266, 0, 2, [this] { alarmService.test(); });
    button("Close", 266, 1, 2, [this] { open(Panel::none); });
}
}
