/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#include "ui/drawing.hpp"
#include "ui/connections/instruments.hpp"

#include <algorithm>
#include <uwd/controls/button.hpp>

namespace helm {
using namespace uwd;
namespace {
using dashboard::Instrument;
using vessel::Q;
using Style = Button::Style;

const char* title(const Instrument& item, bool numeric) {
    if (!numeric) {
        if (item.dial == dashboard::Dial::horizon) return "Artificial horizon";
        if (item.dial == dashboard::Dial::heel) return "Heel";
        if (item.key == Q::TrueWindKn) return "True wind";
    }
    return item.name;
}

Icon symbol(Q key) {
    if (key == Q::SpeedOverGroundKn) return Icon::speed;
    if (key == Q::RateOfTurnDegS) return Icon::ais_headingline_turn_iec;
    if (key == Q::RollDeg || key == Q::PitchDeg) return Icon::ship_sailboat;
    if (key == Q::CourseTrueDeg) return Icon::heading_c_up_proposal;
    return boat::instruments[size_t(vessel::deviceFor(key))].icon;
}
} // namespace

void Helm::addInstrumentEditor() {
    auto& edit = instrumentEditor;
    auto& slots = edit.slots();
    const bool numeric = edit.numeric;
    const auto body = area.body;
    const float width = std::min(body.width - 20, 780 * area.scale);
    const float x = middle(body).x - width / 2;
    const float top = body.y + 6, bottom = body.bottom() - 54;
    const bool narrow = width < 560;
    const auto primary = Style::primary;
    ui.add<Illustration>([](Painter& p, Rect b, const Theme& t) { p.box(b, 0, t.background); }).set_bounds(body);
    auto button = [&](Rect box, std::string label, std::function<void()> action, Style style = Style::plain) -> Button& {
        auto& b = ui.add<Button>(std::move(label), style);
        b.set_bounds(box);
        b.on_tap = std::move(action);
        return b;
    };
    auto heading = [&](Rect box, std::string text, bool error = false) {
        ui.add<Illustration>([text, error](Painter& p, Rect b, const Theme& t) {
            p.text(text, middle(b), 18, error ? t.amber : t.text, Align::center, true, b.width - 6);
        }).set_bounds(box);
    };

    if (edit.picking) {
        const size_t index = *edit.picking;
        std::vector<const Instrument*> options;
        for (const auto& item : dashboard::catalog()) {
            if (!numeric && item.dial == dashboard::Dial::none) continue;
            if (!dashboard::enabled(item.key, model.equipment)) continue;
            if (std::ranges::find(slots, item.key) == slots.end()) options.push_back(&item);
        }
        const size_t cols = narrow ? 1 : 2;
        const float available = bottom - top - 58;
        const size_t rows = std::max(1, int(available / 62));
        const size_t pageSize = cols * rows;
        const auto pages = std::max(size_t{1}, (options.size() + pageSize - 1) / pageSize);
        edit.page = std::min(edit.page, pages - 1);
        button({x, top, 92, 48}, "Back", [&edit] { edit.picking.reset(); edit.changed = true; });
        heading({x + 96, top, width - 96, 48}, numeric ? "Choose a reading" : "Choose a gauge");
        const float w = (width + 6) / cols, h = std::min(84.f, available / rows);
        const auto first = edit.page * pageSize;
        for (size_t i = 0; i < pageSize && first + i < options.size(); ++i) {
            const auto item = *options[first + i];
            auto name = title(item, numeric);
            const Rect box{x + (i % cols) * w, top + 54 + (i / cols) * h, w - 6, h - 5};
            ui.add<HelmButton>(name, [item, name, numeric](Painter& p, Rect b, const Theme& t) {
                p.box(b, 9, t.panel, t.border, 1);
                const float y = middle(b).y;
                p.icon(symbol(item.key), {b.x + 11, y - 16, 32, 32}, t.blue);
                p.text(name, {b.x + 56, y - 9}, 17, t.text, Align::left, true, b.width - 68);
                Text detail(item.label);
                if (const auto* unit = dashboard::scale(item.key).symbol; *unit) detail.add("  ·  ").add(unit);
                if (!numeric && item.dial == dashboard::Dial::horizon) detail = "ROLL  ·  PITCH";
                if (!numeric && item.dial == dashboard::Dial::wind) detail = "ANGLE  ·  SPEED";
                p.text(detail, {b.x + 56, y + 12}, 13, t.muted, Align::left, false, b.width - 68);
            }, [&edit, index, key = item.key] {
                auto& list = edit.slots();
                if (index == list.size()) list.push_back(key);
                else list[index] = key;
                edit.picking.reset();
                edit.changed = true;
            }).set_bounds(box);
        }
        if (options.empty()) heading({x, top + 60, width, 48}, "All available instruments are in use");
        if (pages > 1) {
            auto bw = width * .32f;
            button({x, bottom, bw, 48}, "Previous", [&edit] { --edit.page; edit.changed = true; })
                .set_enabled(edit.page != 0);
            heading({x + bw, bottom, width - 2 * bw, 48}, std::to_string(edit.page + 1) + " / " + std::to_string(pages));
            button({x + width - bw, bottom, bw, 48}, "Next", [&edit] { ++edit.page; edit.changed = true; })
                .set_enabled(edit.page + 1 < pages);
        }
        return;
    }

    const float tabs = narrow ? width : width * .52f;
    const float tabWidth = (tabs - 6) / 2;
    for (bool numbers : {false, true}) {
        button({x + numbers * (tabWidth + 6), top, tabWidth, 48}, numbers ? "Numbers" : "Gauges",
               [&edit, numbers] { edit.numeric = numbers; edit.changed = true; },
               numbers == numeric ? primary : Style::plain);
    }
    const bool hint = !narrow || body.height >= 480;
    if (hint || !edit.message.empty()) {
        const auto box = narrow ? Rect{x, top + 54, width, 36} : Rect{x + tabs + 8, top, width - tabs - 8, 48};
        heading(box, edit.message.empty() ? "Tap a row to replace it" : edit.message, !edit.message.empty());
    }
    const size_t limit = numeric ? dashboard::Layout::maxNumbers : dashboard::Layout::maxGauges;
    const float start = top + 56 + (narrow && (hint || !edit.message.empty()) ? 40 : 0);
    const float step = std::min(74 * area.scale, (bottom - start - 2) / std::min(slots.size() + 1, limit));
    const float side = narrow ? 48 : std::min(68.f, width * .11f);
    auto choose = [&edit](size_t index) {
        edit.picking = index;
        edit.page = 0;
        edit.changed = true;
    };
    for (size_t i = 0; i < slots.size(); ++i) {
        const auto key = slots[i];
        const auto& item = dashboard::definition(key);
        const bool active = dashboard::enabled(key, model.equipment);
        const auto name = title(item, numeric);
        const auto index = std::to_string(i + 1);
        const float y = start + step * i, h = step - 4;
        const Rect row{x, y, width - 3 * (side + 4), h};
        ui.add<HelmButton>("Change " + index, [=](Painter& p, Rect b, const Theme& t) {
            const float cy = middle(b).y;
            p.box(b, 9, t.panel, t.border, 1);
            p.text(active ? index : "OFF", {b.x + 20, cy}, active ? 18 : 11, active ? t.blue : t.amber, Align::center, true);
            if (!narrow) p.icon(symbol(key), {b.x + 42, cy - 15, 30, 30}, t.blue);
            const float pad = narrow ? 38 : 86;
            p.text(name, {b.x + pad, cy}, 17, active ? t.text : t.muted, Align::left, true,
                   b.width - pad - (narrow ? 16 : 116));
            if (!narrow)
                p.text(item.label, {b.right() - 16, cy}, 13, t.muted, Align::right, true, 94);
        }, [choose, i] { choose(i); }).set_bounds(row);
        for (int action = 0; action < 3; ++action) {
            const bool remove = action == 2;
            const bool allowed = remove ? slots.size() > 1 : action == 0 ? i > 0 : i + 1 < slots.size();
            const auto verb = remove ? "Remove " : action ? "Move down " : "Move up ";
            auto& control = ui.add<HelmButton>(verb + index, [=](Painter& p, Rect b, const Theme& t) {
                const auto c = middle(b);
                const auto ink = (remove ? t.red : t.text).with_opacity(allowed ? 1.f : .22f);
                p.box(b, 9, t.face);
                if (remove) {
                    p.line({c.x - 7, c.y - 7}, {c.x + 7, c.y + 7}, 2.4f, ink);
                    p.line({c.x - 7, c.y + 7}, {c.x + 7, c.y - 7}, 2.4f, ink);
                } else {
                    const float dy = action == 0 ? 4 : -4;
                    for (float dx : {-9.f, 9.f}) p.line({c.x + dx, c.y + dy}, {c.x, c.y - dy}, 2.6f, ink);
                }
            }, [&edit, i, action] {
                auto& list = edit.slots();
                if (action == 2) list.erase(list.begin() + i);
                else std::swap(list[i], list[action == 0 ? i - 1 : i + 1]);
                edit.changed = true;
            });
            control.set_bounds({row.right() + 4 + action * (side + 4), y, side, h});
            control.set_enabled(allowed);
        }
    }
    if (slots.size() < limit)
        button({x, start + slots.size() * step, width, step - 4}, numeric ? "+ Add reading" : "+ Add gauge",
               [choose, count = slots.size()] { choose(count); });
    const float bw = (width - 12) / 3;
    button({x, bottom, bw, 48}, "Cancel", [this] { leave(); });
    button({x + bw + 6, bottom, bw, 48}, "Defaults", [&edit] {
        dashboard::Layout defaults;
        edit.slots() = edit.numeric ? defaults.numbers : defaults.gauges;
        edit.changed = true;
    });
    button({x + width - bw, bottom, bw, 48}, "Save", [this, &edit] {
        if (!edit.draft.save(instrumentFile)) {
            edit.message = "Could not save layout";
            edit.changed = true;
            return;
        }
        instrumentLayout = edit.draft;
        layoutError = false;
        leave();
    }, primary);
}
} // namespace helm
