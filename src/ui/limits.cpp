/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/
#include "ui/status.hpp"
#include <format>

namespace helm {
using namespace uwd;
using alarms::Limits;

namespace {
// Each limit is stored in nautical miles, minutes or metres.
Scale shownScale(size_t field) {
    if (field == Limits::tcpa) return {1, Limits::fields[field].unit};
    return field == Limits::depth ? depthScale() : distanceScale();
}
} // namespace

void Helm::applyLimits() {
    const auto effective = limitEditor.saved.effective(limitEditor.overrides);
    trafficLayer.contacts.limits = effective.encounters();
    shallowMetres = effective.values[Limits::depth];
    nextTraffic = {}; // Re-evaluate both sources on the next monitoring tick.
    const alarms::Key key{alarms::Condition::storage, "alarm limits"};
    if (limitEditor.corrupt)
        alarmService.report({key, alarms::Severity::warning, "Invalid alarm limits · using defaults"});
    else alarmService.resolve(key);
}

void Helm::addLimits() {
    auto& edit = limitEditor;
    const auto center = middle(area.body);
    const float width = std::min(460.f, area.body.width - 16);
    const float x = center.x - width / 2, y = center.y - 187;
    auto button = [&](std::string label, float row, int col, int count, auto action,
                      Button::Style style = Button::Style::plain) {
        const auto step = (width - 16) / count;
        auto& key = ui.add<Button>(label, style);
        key.set_bounds({x + 11 + step * col, y + row, step - 6, 48});
        key.on_tap = [this, action] { action(); ui.invalidate(); };
    };
    ui.add<Illustration>([&edit](Painter& p, Rect b, const Theme& t) {
        p.box(b, 14, t.panel, t.border, 1);
        auto line = [&](std::string text, float dy, float size, Color ink) {
            p.text(text, {middle(b).x, b.y + dy}, size, ink, Align::center, true, b.width - 18);
        };
        line("Alarm limits", 24, 21, t.text);
        if (!edit.error.empty()) line(edit.error, 49, 14, t.red);
        else if (edit.corrupt) line("Invalid file · Save to replace", 49, 14, t.amber);
        else line("Tap a limit to edit", 49, 14, t.muted);
    }).set_bounds({x, y, width, 374});

    for (size_t i = 0; i < Limits::count; ++i) {
        auto& row = ui.add<HelmButton>(Limits::fields[i].label, [&edit, i](Painter& p, Rect b, const Theme& t) {
            const auto& f = Limits::fields[i];
            const auto pinned = edit.overrides[i];
            const auto n = pinned.value_or(edit.draft.values[i]);
            const auto text = n == 0 ? "Off" : shownScale(i).limit(n);
            const auto cy = middle(b).y;
            p.box(b, 8, t.face);
            p.text(f.label, {b.x + 12, cy}, 16, t.text, Align::left, false, b.width * .55f);
            p.text(text, {b.right() - 12, cy - (pinned ? 8 : 0)}, 17, pinned ? t.amber : t.blue,
                   Align::right, true, b.width * .37f);
            if (pinned) p.text("CLI · this run", {b.right() - 12, cy + 12}, 12, t.amber, Align::right);
        }, [this, &edit, i] {
            edit.error.clear();
            const auto scale = shownScale(i);
            const auto now = edit.draft.values[i];
            const bool depth = i == Limits::depth;
            enter({.title = tr(Limits::fields[i].label), .unit = scale.symbol,
                   .note = now == 0 ? tr("Now off") : tr("Now {}", scale.limit(now)),
                   .high = scale.show(Limits::fields[i].maximum), .without = depth ? tr("Off") : "",
                   .done = [this, i, scale](std::optional<double> value) {
                       const double stored = value ? scale.store(*value) : 0;
                       limitEditor.draft.values[i] = std::min(stored, Limits::fields[i].maximum);
                   }});
        });
        row.set_bounds({x + 11, y + 68 + 60 * float(i), width - 22, 54});
        row.set_enabled(!edit.overrides[i]);
    }
    button("Cancel", 314, 0, 3, [this] { leave(); });
    button("Defaults", 314, 1, 3, [&edit] {
        for (size_t i = 0; i < Limits::count; ++i)
            if (!edit.overrides[i]) edit.draft.values[i] = Limits{}.values[i];
        edit.error.clear();
    });
    button("Save", 314, 2, 3, [this, &edit] {
        if (!edit.draft.save(edit.file)) {
            edit.error = "Save failed · limits unchanged";
            return;
        }
        edit.saved = edit.draft;
        edit.corrupt = false;
        applyLimits();
        leave();
    }, Button::Style::primary);
}
}
