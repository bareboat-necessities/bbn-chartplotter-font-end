/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/
#include "ui/drawing.hpp"
#include <uwd/controls/button.hpp>
#include <format>

namespace helm {
using namespace uwd;
using alarms::Limits;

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
    const bool keypad = model.panel == Panel::limitKeypad;
    auto button = [&](std::string label, float row, int col, int count, auto action,
                      Button::Style style = Button::Style::plain) {
        const auto step = (width - 16) / count;
        auto& key = ui.add<Button>(label, style);
        key.set_bounds({x + 11 + step * col, y + row, step - 6, 48});
        key.on_tap = [this, action] { action(); ui.invalidate(); };
    };
    ui.add<Illustration>([&edit, keypad](Painter& p, Rect b, const Theme& t) {
        p.box(b, 14, t.panel, t.border, 1);
        auto line = [&](std::string text, float dy, float size, Color ink) {
            p.text(text, {middle(b).x, b.y + dy}, size, ink, Align::center, true, b.width - 18);
        };
        if (keypad) {
            const auto& f = Limits::fields[edit.field];
            line(f.label, 20, 18, t.text);
            line(std::format("{} {}", edit.input.empty() ? "—" : edit.input, f.unit), 50, 24, t.blue);
            auto range = std::format("Above 0 to {} {}", f.maximum, f.unit);
            line(edit.error.empty() ? range : edit.error, 78, 14, edit.error.empty() ? t.muted : t.red);
        } else {
            line("Alarm limits", 24, 21, t.text);
            if (!edit.error.empty()) line(edit.error, 49, 14, t.red);
            else if (edit.corrupt) line("Invalid file · Save to replace", 49, 14, t.amber);
            else line("Tap a limit to edit", 49, 14, t.muted);
        }
    }).set_bounds({x, y, width, 374});

    if (!keypad) {
        for (size_t i = 0; i < Limits::count; ++i) {
            auto& row = ui.add<HelmButton>(Limits::fields[i].label, [&edit, i](Painter& p, Rect b, const Theme& t) {
                const auto& f = Limits::fields[i];
                const auto pinned = edit.overrides[i];
                const auto n = pinned.value_or(edit.draft.values[i]);
                const auto text = n == 0 ? "Off" : std::format("{} {}", n, f.unit);
                const auto cy = middle(b).y;
                p.box(b, 8, t.face);
                p.text(f.label, {b.x + 12, cy}, 16, t.text, Align::left, false, b.width * .55f);
                p.text(text, {b.right() - 12, cy - (pinned ? 8 : 0)}, 17, pinned ? t.amber : t.blue,
                       Align::right, true, b.width * .37f);
                if (pinned) p.text("CLI · this run", {b.right() - 12, cy + 12}, 12, t.amber, Align::right);
            }, [this, &edit, i] {
                edit.field = i;
                edit.input.clear();
                edit.error.clear();
                open(Panel::limitKeypad);
            });
            row.set_bounds({x + 11, y + 68 + 60 * float(i), width - 22, 54});
            row.set_enabled(!edit.overrides[i]);
        }
        button("Cancel", 314, 0, 3, [this] { open(Panel::settings); });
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
            open(Panel::settings);
        }, Button::Style::primary);
        return;
    }

    constexpr const char* keys[]{"1", "2", "3", "4", "5", "6", "7", "8", "9", ".", "0", "Delete"};
    for (int i = 0; i < 12; ++i) {
        button(keys[i], 98 + 53 * (i / 3), i % 3, 3, [&edit, i, key = keys[i]] {
            edit.error.clear();
            if (i == 11) {
                if (!edit.input.empty()) edit.input.pop_back();
            } else if (edit.input.size() < 12 && (i != 9 || edit.input.find('.') == std::string::npos)) {
                if (i == 9 && edit.input.empty()) edit.input = "0";
                edit.input += key;
            }
        });
    }
    const bool depth = edit.field == Limits::depth;
    auto back = [this, &edit] {
        edit.error.clear();
        open(Panel::limits);
    };
    button("Back", 314, 0, depth ? 3 : 2, back);
    if (depth) button("Off", 314, 1, 3, [&edit, back] {
        edit.draft.values[Limits::depth] = 0;
        back();
    });
    button("Done", 314, depth ? 2 : 1, depth ? 3 : 2, [&edit, back] {
        auto value = Limits::parse(edit.field, edit.input);
        if (!value) {
            const auto& f = Limits::fields[edit.field];
            edit.error = std::format("Enter a value above 0 to {} {}", f.maximum, f.unit);
            return;
        }
        edit.draft.values[edit.field] = *value;
        back();
    }, Button::Style::primary);
}
}
