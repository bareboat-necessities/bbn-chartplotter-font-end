/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#include "ui/status.hpp"
#include "ui/connections/instruments.hpp"
#ifndef CHART_API_CHART_CAMERA_ONLY
#include "chart/tools.hpp"
#include <chart_api/chart/sources.hpp>
#endif

#include <chart_api/chart/camera.hpp>
#include <uwd/layout/scroll_view.hpp>

#include <cmath>
#include <ctime>
#include <format>

namespace helm {
using namespace uwd;
using namespace std::chrono_literals;
using enum Level;

namespace {

Notice worst(Notice a, Notice b) { return b.level > a.level ? b : a; }

bool urgent(const Notice& notice) { return notice.level >= warning; }
} // namespace

std::string tr(std::string_view english) { return boat::label(english, boat::language()); }

std::string tr(std::string_view english, std::string_view value) {
    auto text = tr(english);
    if (const auto at = text.find("{}"); at != text.npos) text.replace(at, 2, value);
    return text;
}

std::string Notice::text() const {
    auto line = title;
    if (!suffix.empty()) line += " " + suffix;
    if (!detail.empty()) line += ", " + detail;
    return line;
}

Color ink(Level level, const Theme& t) {
    switch (level) {
    case ok: return t.green;
    case info: return t.blue;
    case off: return t.muted;
    case failure: return t.red;
    default: return t.amber;
    }
}

void mark(Painter& p, Level level, Point c, float r, const Theme& t) {
    const auto color = ink(level, t);
    const float w = std::max(1.6f, r * .24f);
    auto at = [&](float x, float y) { return Point{c.x + x * r, c.y + y * r}; };
    switch (level) {
    case ok:
        p.line(at(-.8f, .1f), at(-.2f, .7f), w, color);
        p.line(at(-.2f, .7f), at(.9f, -.6f), w, color);
        break;
    case info:
        p.ring(c, r, w * .8f, color);
        p.disc(at(0, -.42f), w * .6f, color);
        p.line(at(0, -.05f), at(0, .5f), w, color);
        break;
    case off:
        p.ring(c, r, w * .8f, color);
        p.line(at(-.45f, 0), at(.45f, 0), w, color);
        break;
    case unknown:
        p.ring(c, r, w * .8f, color);
        p.text("?", c, r * 1.35f, color, Align::center, true);
        break;
    case warning:
        p.triangle(at(0, -1), at(-1.1f, .9f), at(1.1f, .9f), color);
        p.line(at(0, -.3f), at(0, .25f), w, t.background);
        p.disc(at(0, .6f), w * .55f, t.background);
        break;
    case failure:
        p.box({c.x - r, c.y - r, 2 * r, 2 * r}, r * .3f, color);
        p.line(at(-.45f, -.45f), at(.45f, .45f), w, t.background);
        p.line(at(-.45f, .45f), at(.45f, -.45f), w, t.background);
        break;
    }
}

std::string elide(const Painter& p, std::string text, float size, bool bold, float width) {
    if (p.measure(text, size, bold) <= width) return text;
    while (!text.empty()) {
        do text.pop_back(); // A whole UTF-8 character
        while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xc0) == 0x80 && text.size() > 1);
        if (!text.empty() && static_cast<unsigned char>(text.back()) >= 0xc0) text.pop_back();
        while (text.ends_with(' ')) text.pop_back();
        if (p.measure(text + "…", size, bold) <= width) break;
    }
    return text + "…";
}

std::vector<std::string> wrapped(const Painter& p, std::string_view text, float size, bool bold, float width, std::size_t lines) {
    std::vector<std::string> out;
    while (!text.empty() && out.size() < lines) {
        std::size_t end = 0, space = 0;
        while (end < text.size()) {
            auto next = end + 1;
            while (next < text.size() && (static_cast<unsigned char>(text[next]) & 0xc0) == 0x80) ++next;
            if (end && p.measure(std::string(text.substr(0, next)), size, bold) > width) break;
            if (std::string_view(" /\\").find(text[end]) != std::string_view::npos) space = end;
            end = next;
        }
        if (out.size() + 1 == lines) {
            out.push_back(elide(p, std::string(text), size, bold, width));
            break;
        }
        if (end < text.size() && space) end = space + 1;
        out.emplace_back(text.substr(0, end));
        text.remove_prefix(end);
    }
    return out;
}

float FactRow::height(std::string_view text, float width) {
    // Nobody can complete a cut path or warning from memory. Give it the lines it needs.
    // There is no font to measure with yet, so letters count as wide ones and gaps as narrow ones.
    float length = 0;
    for (const unsigned char c : text)
        if ((c & 0xc0) != 0x80) length += std::string_view(" .,:;'|()").find(char(c)) != std::string_view::npos ? 5.f : 10.f;
    return 38 + 20.f * float(1 + int(length / (width - 44)));
}

void FactRow::draw(Frame& frame) {
    auto& p = frame.paint;
    const auto& t = frame.theme;
    const auto b = bounds();
    frame.readout(name + ": " + text);
    p.box(b, 7, t.panel, level >= warning ? ink(level, t) : Color{}, 1);
    float x = b.x + 14, y = b.y + 18;
    p.text(elide(p, name, 17, true, b.width - 22), {x, y}, 17, t.text, Align::left, true);
    y += 24;
    const auto color = level >= warning ? ink(level, t) : t.blue;
    if (level >= warning) {
        mark(p, level, {x + 7, y}, 7, t);
        x += 21;
    }
    for (const auto& line : wrapped(p, text, 15, true, b.right() - 8 - x)) {
        p.text(line, {x, y}, 15, color, Align::left, true);
        y += 20;
    }
}

std::string ageText(std::chrono::duration<double> age) {
    const double s = std::max(0., age.count());
    if (s < 60) return std::format("{:.0f} s", std::floor(s));
    if (s < 3600) return std::format("{:.0f} min", std::floor(s / 60));
    if (s < 48 * 3600) return std::format("{:.0f} h", std::floor(s / 3600));
    return std::format("{:.0f} d", std::floor(s / 86400));
}

std::string sizeText(double bytes) {
    if (bytes < 1e9) return std::format("{:.0f} MB", bytes / 1e6);
    return std::format("{:.{}f} GB", bytes / 1e9, bytes < 1e10 ? 1 : 0);
}

void noticeLine(Painter& p, const Notice& notice, Rect b, float size, const Theme& t) {
    const float y = middle(b).y, r = size * .46f;
    mark(p, notice.level, {b.x + r, y}, r, t);
    const float x = b.x + 2 * r + 7, width = b.right() - x;
    const auto color = urgent(notice) || notice.level == unknown ? ink(notice.level, t) : t.text;
    const auto measure = [&](const std::string& text) { return p.measure(text, size, true); };
    // A long warning gets a little smaller before it loses a letter.
    if (const float whole = measure(notice.title + " " + notice.suffix); whole > width)
        size *= std::max(.8f, width / whole);
    const float tail = notice.suffix.empty() ? 0 : measure(" " + notice.suffix);
    const auto title = elide(p, notice.title, size, true, width - tail);
    p.text(title, {x, y}, size, color, Align::left, true);
    if (tail) p.text(notice.suffix, {x + measure(title + " "), y}, size, color, Align::left, true);
}

void StatusStrip::draw(Frame& frame) {
    auto& p = frame.paint;
    const auto& t = frame.theme;
    const auto cells = read();
    std::string line = "Status";
    for (const auto& cell : cells) line += ". " + cell.text();
    frame.readout(line);

    const auto b = bounds();
    const float s = scale;
    p.box(b, 0, t.background);
    p.line({b.x, b.y + .5f}, {b.right(), b.y + .5f}, 1, t.border);
    // A tab on the upper edge shows that there is more above it.
    const Point tab{middle(b).x, b.y + 5 * s};
    p.line({tab.x - 9 * s, tab.y}, {tab.x, tab.y - 3.f * s}, 1.6f * s, t.muted);
    p.line({tab.x, tab.y - 3.f * s}, {tab.x + 9 * s, tab.y}, 1.6f * s, t.muted);
    if (compact) {
        // Chart and GPS above, scale and depth unit below.
        constexpr size_t order[]{0, 3, 1, 2};
        const float half = b.width / 2;
        for (size_t i = 0; i < 4; ++i)
            noticeLine(p, cells.at(order[i]),
                       {b.x + 9 + half * float(i % 2), b.y + 7 + 20 * float(i / 2), half - 14, 20}, 13, t);
    } else {
        constexpr float share[]{.265f, .23f, .215f, .29f};
        float x = b.x + 12 * s;
        for (size_t i = 0; i < 4; ++i) {
            const float w = (b.width - 12 * s) * share[i];
            const auto& cell = cells.at(i);
            const bool plain = cell.detail.empty();
            noticeLine(p, cell, {x, b.y + (plain ? 15 : 8) * s, w - 12 * s, 20 * s}, 14 * s, t);
            if (!plain) {
                const float left = x + 2 * 14 * s * .46f + 7;
                p.text(elide(p, cell.detail, 12 * s, false, x + w - 10 * s - left), {left, b.y + 35 * s}, 12 * s,
                       t.muted, Align::left);
            }
            x += w;
        }
    }
    if (pressed() || hovered()) p.box(b, 0, t.text.with_opacity(pressed() ? .2f : .06f));
    draw_focus(frame, b.inset(2), 6);
}

void ChartNotice::draw(Frame& frame) {
    auto& p = frame.paint;
    const auto& t = frame.theme;
    const auto lines = read();
    std::string said;
    for (const auto& line : lines) said += (said.empty() ? "" : ". ") + line.text();
    frame.readout(said);
    const auto b = bounds();
    const float h = 26 * scale;
    float y = fromTop ? b.y : b.bottom() - h * float(lines.size());
    for (const auto& line : lines) {
        const float size = 13 * scale;
        const auto text = line.title + (line.suffix.empty() ? "" : " " + line.suffix);
        const float wanted = p.measure(text, size, true) + 2 * size * .46f + 7 + 18 * scale;
        const Rect box{b.x, y, std::min(b.width, wanted), h - 2};
        p.box(box, 6, t.panel.with_opacity(.94f), urgent(line) ? ink(line.level, t) : t.border, 1);
        noticeLine(p, line, {box.x + 8 * scale, box.y, box.width - 12 * scale, box.height}, size, t);
        y += h;
    }
}

void CheckRow::draw(Frame& frame) {
    auto& p = frame.paint;
    const auto& t = frame.theme;
    const auto state = read().state;
    frame.readout(name + ": " + state.text());
    const auto b = bounds();
    p.box(b, 7, t.panel, urgent(state) ? ink(state.level, t) : Color{}, 1);
    const float x = b.x + 42, y = middle(b).y;
    mark(p, state.level, {b.x + 21, y}, 9, t);
    const auto color = urgent(state) || state.level == unknown ? ink(state.level, t) : t.text;
    auto value = state.title + (state.suffix.empty() ? "" : " " + state.suffix);
    if (wide) {
        const float split = x + 142;
        p.text(name, {x, y}, 17, t.text, Align::left, true, split - x - 8);
        const float width = b.right() - split - 8;
        p.text(elide(p, value, 16, true, width), {split, y - (state.detail.empty() ? 0 : 10.f)}, 16, color,
               Align::left, true);
        p.text(elide(p, state.detail, 13, false, width), {split, y + 12}, 13, t.muted, Align::left);
    } else {
        const float width = b.right() - x - 6;
        p.text(elide(p, name, 14, false, width), {x, y - 20}, 14, t.muted, Align::left);
        p.text(elide(p, value, 15, true, width), {x, y}, 15, color, Align::left, true);
        p.text(elide(p, state.detail, 12, false, width), {x, y + 19}, 12, t.muted, Align::left);
    }
}

// Chart facts ---------------------------------------------------------------

void Helm::watchCharts() {
    auto& events = engine->events();
    const auto changed = [this](const auto&) { chartsChanged = true; };
    chartEvents.push_back(events.subscribe<chart::ChartLoading>([this](const auto&) {
        chartWatch.restarted();
        chartsChanged = true;
    }));
    chartEvents.push_back(events.subscribe<chart::ChartReady>([this](const auto& e) {
        chartWatch.ready(e.chartId);
        chartsChanged = true;
    }));
    chartEvents.push_back(events.subscribe<chart::ChartFailed>([this](const auto& e) {
        chartWatch.failed(e.chartId, e.reason);
        chartsChanged = true;
    }));
    chartEvents.push_back(events.subscribe<chart::CoverageChanged>(changed));
    chartEvents.push_back(events.subscribe<chart::DepthAvailabilityChanged>(changed));
    chartEvents.push_back(events.subscribe<chart::OverzoomChanged>(changed));
    chartEvents.push_back(events.subscribe<chart::ChartStackChanged>(changed));
    chartEvents.push_back(events.subscribe<chart::ActiveChartsChanged>(changed));
    chartEvents.push_back(events.subscribe<chart::LayerChanged>(changed));
    chartEvents.push_back(events.subscribe<chart::OptionsChanged>(changed));
}

// Something on the screen counts seconds.
bool Helm::aging(gpsd::Clock::time_point now) const {
    return model.panel == Panel::status || (liveSession && !model.replay && lastFix && now - *lastFix >= fixQuiet);
}

bool Helm::refreshCharts() {
    // The end of loading has no event of its own.
    const auto now = gpsd::Clock::now();
    const auto camera = view();
    if (!chartsChanged && camera == chartView && now < nextChartPoll) return false;
    chartsChanged = false;
    chartView = camera;
    nextChartPoll = now + 250ms;
    const auto display = engine->options().snapshot().display;
    const auto& layers = engine->layers();
    auto painted = layers.painted();
    return chartWatch.update({.stack = layers.chartStack(),
                              .painted = std::move(painted.charts),
                              .pending = std::move(painted.pending),
                              .nautical = layers.status(chart::Layer::nauticalCharts),
                              .soundings = display.soundings,
                              .unit = static_cast<charts::SoundingUnit>(display.soundingUnits),
                              .displayed = ::chart::displayedScale(camera),
                              .world = ::chart::usesWorldOverview(camera, engine->actions().viewport()),
                              .attached = vulkan});
}

Notice Helm::chartNotice() const {
    const auto& s = chartWatch.status();
    const auto lacking = [&]() -> Notice {
#ifndef CHART_API_CHART_CAMERA_ONLY
        if (tools && tools->library.installed == 0u && engine->options().snapshot().charts.localInputs.empty())
            return {warning, tr("NO CHARTS INSTALLED"), {}, tr("Basemap only, no depths")};
#endif
        if (s.world) return {info, tr("World view"), {}, tr("Zoom in for charts")};
        return {warning, tr("NO DETAILED CHART"), {}, tr("Basemap only, no depths")};
    };
    using enum charts::Coverage;
    switch (s.coverage) {
    case failed: return {failure, tr("CHART FAILED"), {}, s.failure};
    case loading: return {info, tr("LOADING CHARTS"), {}, s.pending ? tr("{} to load", std::to_string(s.pending)) : ""};
    case hidden: return {warning, tr("CHARTS HIDDEN"), {}, tr("The chart layer is off")};
    case limited: return {warning, tr("CHART NOT SHOWN"), {}, tr("Not enough memory")};
    case basemap: return lacking();
    case charts::Coverage::unknown: return {Level::unknown, tr("NO CHART DISPLAY"), {}, tr("Demonstration drawing")};
    default: break;
    }
    if (s.name.empty()) {
        if (s.world) return {info, tr("World view"), {}, tr("Zoom in for charts")};
        return {warning, tr("NO CHART HERE"), {}, tr("Only beside the center")};
    }
    Notice shown{ok, s.name};
    shown.suffix = s.native ? charts::scaleText(s.native) : tr("scale unknown");
    if (s.approximate && s.native) shown.suffix = "~" + shown.suffix;
    shown.detail = engine->options().snapshot().network.offline ? tr("Offline, downloads off") : tr("Downloads allowed");
    if (s.pending) shown.detail = tr("{} to load", std::to_string(s.pending));
    return shown;
}

Notice Helm::scaleNotice() const {
    const auto& s = chartWatch.status();
    Notice notice{ok, tr("View {}", charts::scaleText(s.displayed))};
    if (s.name.empty() || !s.factor) {
        notice.level = s.world ? info : Level::unknown;
        notice.detail = s.world ? "" : tr("Chart scale unknown");
        return notice;
    }
    const auto factor = (s.approximate ? "~" : "") + ::chart::navigation::magnificationText(s.factor) + "×";
    const auto view = std::exchange(notice.title, {});
    switch (s.zoom) {
    case charts::ZoomLevel::extreme: return {failure, tr("EXTREME OVERZOOM"), factor, view};
    case charts::ZoomLevel::warning: return {warning, tr("OVERZOOM"), factor, view};
    case charts::ZoomLevel::enlarged: return {info, tr("Enlarged"), factor, view};
    default: return {ok, view, {}, s.factor > 1 ? tr("Slightly enlarged") : tr("Within chart scale")};
    }
}

Notice Helm::depthNotice() const {
    const auto& s = chartWatch.status();
    if (s.coverage == charts::Coverage::unknown) {
        using enum Units::Depth;
        const auto unit = units().depth;
        return {info, tr(unit == feet ? "Depths in feet" : unit == fathoms ? "Depths in fathoms" : "Depths in metres"),
                {}, tr("Demonstration drawing")};
    }
    if (s.units == "METERS") return {ok, tr("Depths in metres"), {}, tr("All charts in view")};
    if (s.units == "FEET") return {ok, tr("Depths in feet"), {}, tr("All charts in view")};
    if (s.units == "FATHOMS") return {ok, tr("Depths in fathoms"), {}, tr("All charts in view")};
    if (s.units == "MIXED UNITS") return {warning, tr("MIXED UNITS"), {}, tr("Charts differ in depth unit")};
    if (s.units == "UNITS UNKNOWN") return {warning, tr("UNITS UNKNOWN"), {}, tr("Check the chart notes")};
    return {off, tr("No charted depths")};
}

Notice Helm::gpsNotice() const {
    const auto at = model.position();
    const auto place = at ? positionText(*at) : tr("Position unavailable");
    if (!model.gps) return {info, tr("SIMULATED GPS"), {}, place};
    if (model.replay) return at ? Notice{info, tr("VOYAGE REPLAY"), {}, place} : Notice{warning, tr("REPLAY WITHOUT FIX")};
    const auto age = lastFix ? gpsd::Clock::now() - *lastFix : gpsd::Clock::duration{};
    const auto since = lastFix ? ageText(age) : "";
    const auto advice = tr("Tap to check receivers");
    switch (model.gps->status) {
    case gpsd::Status::valid:
        if (lastFix && age >= fixQuiet) return {warning, tr("NO NEW FIX"), since, place};
        if (model.gps->fix.fix == chart::FixQuality::degraded) return {warning, tr("ESTIMATED POSITION"), {}, place};
        return {ok, tr("GPS fix"), {}, place};
    case gpsd::Status::searching: return {warning, tr("SEARCHING FOR GPS"), since, advice};
    case gpsd::Status::noFix: return {failure, tr("NO GPS FIX"), since, advice};
    case gpsd::Status::stale: return {failure, tr("GPS STALE"), since, advice};
    case gpsd::Status::ambiguous: return {failure, tr("MULTIPLE GPS SOURCES"), {}, advice};
    case gpsd::Status::disabled: return {warning, tr("GPS OFF"), {}, advice};
    default: return {failure, tr("GPS DISCONNECTED"), since, advice};
    }
}

void Helm::addStatusStrip() {
    const auto read = [this] {
        StatusStrip::Cells cells{chartNotice(), scaleNotice(), depthNotice(), gpsNotice()};
        if (model.mobActive || model.mark) cells[2] = {failure, tr("MOB ACTIVE")};
        return cells;
    };
    ui.add<StatusStrip>(read, area.compact, area.scale, [this] { open(Panel::status); }).set_bounds({0, area.body.bottom(), ui.bounds().width, 48 * area.scale});
}

void Helm::addChartNotice() {
    const auto r = area.chart;
    const float s = area.scale, h = 52 * s;
    // Leave the zoom buttons and, without a renderer, the drawn scale bar free.
    float width = r.width - 48 * s - 27, top = r.y + 9, bottom = r.bottom() - (vulkan ? 9 : 62);
    bool fromTop{};
#ifndef CHART_API_CHART_CAMERA_ONLY
    // The consoles for MOB, routes and measuring take the lower edge, and the
    // chart manager takes the page.
    fromTop = tools && chartBusy();
    if (fromTop && tools->packs.open()) return;
    if (fromTop && guidanceBounds()) top = guidanceBounds()->bottom() + 6;
    if (const auto anchor = anchorBounds(); anchor && !fromTop) {
        // Beside the anchor button if there is room for the longest warning, or above it.
        if (const float beside = anchor->x - r.x - 18; beside >= 260 * s) width = std::min(width, beside);
        else bottom = anchor->y - 6;
    }
#endif
    auto& notice = ui.add<ChartNotice>([this] {
          std::vector<Notice> lines;
          auto problem = worst(chartNotice(), scaleNotice());
          if (urgent(problem)) {
              problem.detail.clear();
              lines.push_back(std::move(problem));
          }
          auto depth = depthNotice();
          depth.detail.clear();
          if (depth.level == ok) depth.level = info;
          lines.push_back(std::move(depth));
          return lines;
      }, s, fromTop);
    notice.set_bounds({r.x + 9, fromTop ? top : bottom - h, width, h});
#ifndef CHART_API_CHART_CAMERA_ONLY
    queryView.notice = &notice;
    queryView.noticeHome = notice.bounds();
#endif
}
} // namespace helm
