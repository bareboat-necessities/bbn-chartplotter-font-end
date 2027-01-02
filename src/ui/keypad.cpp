/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// One number on large keys, for a boat without a keyboard.
#include "ui/status.hpp"
#include <charconv>
#include <cmath>
#include <format>

namespace helm {
using namespace uwd;

std::optional<double> Helm::NumberEntry::parse() const {
    double value{};
    const auto end = input.data() + input.size();
    const auto [last, problem] = std::from_chars(input.data(), end, value);
    if (input.empty() || last != end || problem != std::errc{} || !std::isfinite(value)) return {};
    // The highest value shows rounded to two decimals.
    if (value < 0 || (!zero && value == 0) || value > high + .005) return {};
    return std::min(value, high);
}

std::string Helm::NumberEntry::range() const {
    return std::format("{} – {:.6g} {}", zero ? "0" : tr("above 0"), std::round(high * 100) / 100, unit);
}

void Helm::enter(NumberEntry next) {
    entry = std::move(next);
    visit(Panel::keypad);
}

void Helm::addKeypad() {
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
    ui.add<Illustration>([this](Painter& p, Rect b, const Theme& t) {
        p.box(b, 14, t.panel, t.border, 1);
        auto line = [&](std::string text, float dy, float size, Color ink) {
            p.text(text, {middle(b).x, b.y + dy}, size, ink, Align::center, true, b.width - 18);
        };
        line(entry.title, 20, 18, t.text);
        line((entry.input.empty() ? "—" : entry.input) + " " + entry.unit, 50, 24, t.blue);
        const auto hint = entry.note + "  ·  " + entry.range();
        line(entry.error.empty() ? hint : entry.error, 78, 14, entry.error.empty() ? t.muted : t.red);
    }).set_bounds({x, y, width, 374});
    constexpr const char* keys[]{"1", "2", "3", "4", "5", "6", "7", "8", "9", ".", "0", ""};
    for (int i = 0; i < 12; ++i) {
        button(i == 11 ? tr("Delete") : keys[i], 98 + 53 * float(i / 3), i % 3, 3, [this, i, key = keys[i]] {
            auto& input = entry.input;
            entry.error.clear();
            if (i == 11) {
                if (!input.empty()) input.pop_back();
            } else if (input.size() < 12 && (i != 9 || input.find('.') == std::string::npos)) {
                if (i == 9 && input.empty()) input = "0";
                input += key;
            }
        });
    }
    // The action may open another panel, which must find this one closed.
    auto finish = [this](std::optional<double> value) {
        const auto done = entry.done;
        leave();
        done(value);
    };
    const bool without = !entry.without.empty();
    button(tr("Back"), 314, 0, without ? 3 : 2, [this] { leave(); });
    if (without) button(entry.without, 314, 1, 3, [finish] { finish({}); });
    button(tr("Done"), 314, without ? 2 : 1, without ? 3 : 2, [this, finish] {
        const auto value = entry.parse();
        if (value) finish(value);
        else entry.error = tr("Enter a value: {}", entry.range());
    }, Button::Style::primary);
}
} // namespace helm
