#include "display.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <cstdio>
namespace helm::radar {
void Display::draw(uwd::Painter &p, uwd::Rect b, const uwd::Theme &t, int mode) const {
    using uwd::Point;
    uwd::Painter::Clip clip(p, b);
    p.box(b, 0, uwd::rgb(0x030d17));
    const Point c{b.x + b.width / 2, b.y + b.height / 2};
    const float radius = std::min(b.width, b.height) / 2 - 26;
    const auto wall =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
    const bool course = north && data.nav.course && wall >= data.nav.courseMs && wall - data.nav.courseMs < 2000;
    const bool head = orientation == Orientation::head || !north;
    const float rotation = (!head && orientation == Orientation::course && course)
                               ? float(*data.nav.course / uwd::radians_per_degree)
                               : 0;
    const float slot = 360.f / std::max(1u, data.source.slots);
    const auto now = Clock::now();
    const auto grid = t.blue.with_opacity(.42f);
    p.disc(c, radius, uwd::rgb(0x06121f), grid, 1.4);
    for (int a = 0; a < 360; a += 5) {
        auto end = uwd::polar(c, radius, a);
        p.line(uwd::polar(c, radius - (a % 30 ? 4 : 8), a), end, 1, grid);
        if (a % 30 == 0) {
            char label[12];
            std::snprintf(label, sizeof label, "%03d", int(std::lround(rotation + a)) % 360);
            p.text(label, uwd::polar(c, radius + 11, a), 11, t.muted);
        }
    }
    if (rings)
        for (int i = 1; i <= 4; ++i) {
            p.ring(c, radius * i / 4, 1, grid);
            if (i < 4 && radius > 110) {
                char nm[16];
                std::snprintf(nm, sizeof nm, "%.2f", data.range * i / 7408.);
                p.text(nm, {c.x + radius * i / 4, c.y + 10}, 10, t.muted);
            }
        }
    if (relative) {
        const float factor = mode == 0 ? 1.f : mode == 1 ? .72f : .45f;
        for (auto &o : rows) {
            auto &r = o.spoke;
            if (o.relativeDeadline <= now || (!head && (!r.bearing || r.deadline <= now))) continue;
            auto angle = (head ? r.angle : *r.bearing) * slot - rotation;
            const auto step = radius / (r.samples.size() - 1);
            unsigned span = 1;
            if (data.source.sparse) {
                for (unsigned i = 1; i <= std::min(16u, data.source.slots / 256); ++i) {
                    const auto &next = rows[(r.angle + i) % rows.size()];
                    if (next.relativeDeadline <= now) continue;
                    if (next.spoke.sequence == r.sequence + 1 && next.spoke.received - r.received < 100ms &&
                        (head || (next.spoke.bearing && next.spoke.deadline > now &&
                                  (*next.spoke.bearing + rows.size() - *r.bearing) % rows.size() == i)))
                        span = i;
                    break;
                }
            }
            for (size_t i = 0; i < r.samples.size();) {
                const auto index = r.samples[i];
                const size_t start = i++;
                while (i < r.samples.size() && r.samples[i] == index) ++i;
                if (!index) continue;
                auto col = data.source.legend[index];
                uwd::Color ink{std::uint8_t(col.red * factor), std::uint8_t(col.green * factor),
                               std::uint8_t(col.blue * factor), col.alpha};
                auto from = std::max(0.f, (start - .5f) * step), to = std::min(radius, (i - .5f) * step);
                const float a = angle + slot * (span - 1) * .5f;
                p.line(uwd::polar(c, from, a), uwd::polar(c, to, a),
                       std::max(1.f, to * slot * span * uwd::radians_per_degree), ink);
            }
        }
    }
    if (markers) {
        p.ring(c, radius * vrm, 1.5, t.amber);
        p.line(c, uwd::polar(c, radius, ebl - rotation), 1.5, t.amber);
    }
    if (north && data.range > 0)
        for (auto &[id, target] : data.targets.items()) {
            if (!target.contains("position")) continue;
            auto &pos = target.at("position");
            float dist = pos.value("distance", -1.);
            if (dist < 0 || dist > data.range || !pos.contains("bearing")) continue;
            auto q = uwd::polar(c, radius * dist / data.range,
                                float(pos.at("bearing").get<double>() / uwd::radians_per_degree) -
                                    (head ? heading.value_or(0) * slot : rotation));
            auto state = target.value("status", "");
            auto ink = state == "tracking" ? t.green : state == "lost" ? t.red : t.amber;
            p.ring(q, 8, 1.5, ink);
            p.text("R" + id, {q.x, q.y - 16}, 12, ink);
        }
    p.disc(c, 3, t.text);
    p.text(head                                             ? "HEAD UP · R"
           : (orientation == Orientation::course && course) ? "COURSE UP · T"
                                                            : "NORTH UP · T",
           {b.x + 9, b.y + 14}, 12, t.blue, uwd::Align::left);
    bool derived =
        std::ranges::any_of(rows, [&](auto &o) { return o.spoke.deadline > now && o.spoke.derivedBearing; });
    p.text(north ? (data.demo ? "SIM HDG"
                    : derived ? "SK HDG"
                              : "Radar HDG")
                 : "Relative",
           {b.x + 9, b.bottom() - 14}, 12, t.muted, uwd::Align::left);
    if (!relative) {
        p.box({c.x - 111, c.y - 20, 222, 40}, 6, t.panel);
        p.text(data.online ? reason : data.connection, c, 16, t.amber);
    }
}
} // namespace helm::radar
