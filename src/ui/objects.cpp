#include "chart/tools.hpp"
#include "ui/drawing.hpp"
#include <chart_api/chart/coordinates.hpp>
#include <uwd/controls/button.hpp>
#include <uwd/controls/keyboard.hpp>
#include <uwd/controls/text_input.hpp>
#include <algorithm>
#include <charconv>
#include <format>

namespace helm {
using namespace uwd;
namespace {
constexpr const char* categories[]{"Any type", "Marinas", "Anchorages", "Moorings", "Fuel", "Services",
                                  "Slipways", "Locks", "Bridges", "Lights", "Buoys", "Hazards", "Rescue"};

// The chart states these in metres, without saying so.
constexpr std::string_view depthAttributes[]{"depthRangeMinimumValue", "depthRangeMaximumValue", "valueOfDepthContour",
                                             "valueOfSounding", "defaultClearanceDepth", "surroundingDepth"};

std::string shownValue(const chart::Attribute& attribute) {
    double metres{};
    const auto& text = attribute.value;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), metres);
    const bool depth = std::ranges::find(depthAttributes, attribute.name) != std::end(depthAttributes);
    const bool number = error == std::errc{} && end == text.data() + text.size();
    return depth && number ? depthScale().limit(metres) : text;
}
}

void Helm::inspectObjects(Point at, bool always) {
    if (!tools || model.page != Page::chart || model.panel != Panel::none || choosingAnchor || chartBusy()) return;
    auto hit = engine->queries().pick({at.x, at.y}, 8);
    if (!always && (!hit || hit.value().features.empty())) return;
    auto& o = tools->objects;
    if (hit) o.pick = std::move(hit.value());
    o.message = !hit ? "Pick unavailable" : o.pick.raster ? "Raster chart" : "No object here";
    open(Panel::objects);
    objectDetails();
}

void Helm::objectDetails() {
    auto& o = tools->objects;
    o.offset = 0;
    o.lines.clear();
    o.location.reset();
    if (!o.size()) return;
    const auto* result = o.results ? &o.results->objects[o.index] : nullptr;
    o.location = result ? std::optional{result->position} : o.pick.position;
    const auto& id = result ? result->feature.id : o.pick.features[o.index];
    auto feature = engine->queries().feature(id);
    auto& lines = o.lines;
    if (result) {
        lines.push_back(result->feature.name + " · " + result->feature.objectClass);
        lines.push_back(distanceScale().text(result->distanceMeters / 1852, 2) + " from chart center");
        if (result->depthMeters) lines.push_back("Depth " + depthScale().limit(*result->depthMeters));
        if (result->clearanceMeters) lines.push_back("Clearance " + lengthScale().limit(*result->clearanceMeters));
    }
    if (!feature) {
        lines.push_back("Details unavailable");
        return;
    }
    const auto& f = feature.value();
    if (!result) lines.push_back(f.objectClass + " · " + f.description);
    lines.push_back("Source · " + (f.chart.cell.empty() ? f.chart.source : f.chart.cell));
    if (f.incomplete) lines.push_back("Incomplete chart data");
    for (const auto& depth : f.depths)
        if (depth.value)
            lines.push_back(depth.attribute + " " + (depth.units == "m" ? depthScale().limit(*depth.value)
                                                     : std::format("{:g} {}", *depth.value, depth.units)) +
                            " " + depth.datum);
    for (const auto& a : f.attributes) lines.push_back(a.name + " · " + shownValue(a));
}

void Helm::pollObjects() {
    auto& o = tools->objects;
    if (model.panel != Panel::objects || !o.pending) return;
    using enum chart::OperationState;
    auto state = o.pending->operation.state();
    if (state == queued || state == running || state == paused) return;
    auto result = o.pending->result();
    o.pending.reset();
    if (!result) o.message = "Search unavailable";
    else {
        o.results = result.value();
        o.message = o.results->incomplete ? "Incomplete search" : "No matches";
        objectDetails();
    }
    rebuild();
}

void Helm::addObjects() {
    auto& o = tools->objects;
    const auto r = area.body;
    const float w = std::min(620.f, r.width - 12), h = std::min(510.f, r.height - 8);
    const float x = middle(r).x - w / 2, y = middle(r).y - h / 2;
    const size_t rows = std::max(1, int((h - 254) / 24));
    ui.add<Illustration>([&o, rows](Painter& p, Rect b, const Theme& t) {
        p.box(b, 12, t.panel, t.border, 1);
        auto line = [&](std::string label, float offset, Color ink) {
            p.text(label, {middle(b).x, b.y + offset}, 16, ink, Align::center, true, b.width - 16);
        };
        line("Chart objects", 24, t.text);
        auto caption = o.message;
        if (o.size()) {
            caption = std::format("{} / {}", o.index + 1, o.size());
            if (o.results ? o.results->more : o.pick.truncated) caption += "+";
            if (o.results && o.results->incomplete) caption += " · incomplete";
        }
        line(caption, 174, t.amber);
        for (size_t n = 0; n < rows && n + o.offset < o.lines.size(); ++n)
            line(o.lines[n + o.offset], 202 + n * 24, t.text);
    }).set_bounds({x, y, w, h});
    auto button = [&](std::string label, int i, int n, float dy, auto action, bool enabled = true) {
        auto& b = ui.add<Button>(label);
        b.set_bounds({x + i * w / n + 3, y + dy, w / n - 6, 48});
        b.set_enabled(enabled);
        b.on_tap = [this, action] { action(); objectsChanged = true; };
    };
    auto& name = ui.add<TextInput>(o.name);
    name.set_bounds({x + 5, y + 48, w - 10, 48});
    name.set_placeholder("Object name");
    name.set_max_length(96);
    name.on_change = [&o](std::string_view text) { o.name = text; };
    name.set_enabled(!o.pending);
    button(categories[o.category], 0, 2, 102, [&o] { o.category = (o.category + 1) % std::size(categories); },
           !o.pending);
    button(o.pending ? "Cancel" : "Search", 1, 2, 102, [this, &o] {
        if (o.pending) {
            o.cancel();
            o.message = "Search cancelled";
            return;
        }
        o.results.reset();
        o.pick = {};
        o.index = 0;
        objectDetails();
        if (!o.category && o.name.empty()) {
            o.message = "Enter a name or select a type";
            return;
        }
        auto center = ::chart::toGeographic(view().center);
        chart::ObjectRequest request{.name = o.name, .near = {center.latitude, center.longitude}};
        if (o.category) request.kinds = chart::objectKinds(static_cast<chart::ObjectCategory>(o.category - 1));
        auto task = engine->queries().findObjectsAsync(std::move(request));
        if (task) o.pending = std::move(task.value());
        o.message = o.pending ? "Searching…" : "Search unavailable";
    });
    button("Next", 0, 4, h - 54, [this, &o] { o.index = (o.index + 1) % o.size(); objectDetails(); }, o.size() > 1);
    button("More", 1, 4, h - 54, [&o, rows] {
        o.offset += rows;
        if (o.offset >= o.lines.size()) o.offset = 0;
    }, o.lines.size() > rows);
    button("Locate", 2, 4, h - 54, [this, &o] {
        if (o.location && engine->actions().centerOn(*o.location)) {
            follow = awaitingFirstFix = false;
            open(Panel::none);
        }
    }, bool(o.location));
    button("Close", 3, 4, h - 54, [this] { open(Panel::none); });
    ui.add<Keyboard>();
}
}
