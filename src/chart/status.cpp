/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#include "chart/status.hpp"

#include <algorithm>
#include <cmath>

namespace helm::charts {
namespace {
namespace nav = ::chart::navigation;
using enum Coverage;
using Reason = api::VisibilityReason;

Coverage covered(const Scene& scene, bool failure) {
    if (!scene.attached) return unknown;
    if (!scene.nautical.requested) return hidden;
    if (scene.nautical.effective) return failure ? failed : detailed;
    switch (scene.nautical.reason) {
    case Reason::disabled:
    case Reason::parentDisabled: return hidden;
    case Reason::loading:
    case Reason::preparationPending: return loading;
    case Reason::failed: return failed;
    case Reason::resourceLimited: return limited;
    default: return failure ? failed : scene.pending.empty() ? basemap : loading;
    }
}

// The rule of the viewer's chart bar. A scan does not count as the chart on
// top while a vector chart is drawn there too.
const api::PaintedChart* topmost(const Scene& scene) {
    const api::PaintedChart* top{};
    for (const auto& chart : scene.painted) {
        if (top && chart.rasterDepthUnits && !top->rasterDepthUnits) continue;
        if (std::ranges::find(scene.stack, chart.id, &api::ChartEntry::id) != scene.stack.end()) top = &chart;
    }
    return top;
}
} // namespace

bool Watch::update(const Scene& scene) {
    Status next;
    next.world = scene.world;
    next.displayed = scene.displayed;
    next.pending = scene.pending.size();
    next.basic = std::ranges::any_of(scene.painted, &api::PaintedChart::basicSymbols);
    // A failure far away is no news for the chart in front of the user.
    for (const auto& [id, reason] : failures) {
        const bool here = id.empty() || !scene.nautical.effective ||
                          std::ranges::find(scene.stack, id, &api::ChartEntry::id) != scene.stack.end() ||
                          std::ranges::find(scene.pending, id) != scene.pending.end();
        if (!here || !scene.attached) continue;
        next.failure = id.empty() ? reason : reason.empty() ? shortName(id) : shortName(id) + " · " + reason;
        break;
    }
    next.coverage = covered(scene, !next.failure.empty());

    const bool charted = scene.attached && scene.nautical.requested && !scene.world;
    nav::Units units;
    if (charted) {
        for (const auto& chart : scene.painted) {
            if (chart.rasterDepthUnits) units.add(nav::printedUnit(*chart.rasterDepthUnits));
            else if (scene.soundings && chart.soundings) units.add(scene.unit);
        }
        // Contour labels and object details use the selected unit as well.
        if (!units.first && !scene.painted.empty()) units.add(scene.unit);
    }
    next.units = units.label();

    const auto* top = charted ? topmost(scene) : nullptr;
    const bool replacing = !top && charted && !now.id.empty() &&
                           std::ranges::find(scene.pending, now.id) != scene.pending.end() &&
                           std::ranges::find(scene.stack, now.id, &api::ChartEntry::id) != scene.stack.end();
    if (replacing) {
        // Its tiles are being replaced. Keep the warning on for that moment.
        next.id = now.id;
        next.name = now.name;
        next.native = now.native;
        next.approximate = now.approximate;
        next.edition = now.edition;
        next.update = now.update;
        next.issued = now.issued;
    }
    if (top) {
        const auto& entry = *std::ranges::find(scene.stack, top->id, &api::ChartEntry::id);
        next.id = top->id;
        next.name = entry.name.empty() ? shortName(top->id) : entry.name;
        next.native = top->nativeScale ? top->nativeScale : entry.nativeScale;
        next.approximate = top->rasterDepthUnits || top->community || !top->nativeScale;
        next.edition = entry.edition;
        next.update = entry.update;
        next.issued = entry.issueDate;
    }
    if (!next.id.empty()) {
        // The thresholds have hysteresis for one chart. Another one starts afresh.
        const auto before = next.id == now.id ? now.zoom : ZoomLevel::normal;
        if (const auto ratio = nav::magnification(next.native, scene.displayed, before)) {
            next.zoom = ratio->level;
            next.factor = ratio->factor;
        }
    }
    if (next == now) return false;
    now = std::move(next);
    return true;
}

void Watch::failed(const std::string& chart, const std::string& reason) { failures[chart] = reason; }

void Watch::ready(const std::string& chart) {
    failures.erase(chart);
    failures.erase(std::string{}); // The loader works again.
}

std::string shortName(const std::string& id) {
    const auto slash = id.find_last_of("/\\");
    auto name = slash == id.npos ? id : id.substr(slash + 1);
    if (slash == id.npos) {
        if (const auto colon = name.find(':'); colon != name.npos) name.erase(0, colon + 1);
    } else if (const auto dot = name.rfind('.'); dot != name.npos && dot) {
        name.erase(dot);
    }
    return name;
}

std::string scaleText(double denominator) {
    if (!(denominator > 0) || !std::isfinite(denominator)) return {};
    // Three figures. The last digits of a scale on the screen carry no meaning.
    const double step = std::pow(10., std::max(0., std::floor(std::log10(denominator)) - 2));
    auto digits = std::to_string(std::llround(std::round(denominator / step) * step));
    for (int i = int(digits.size()) - 3; i > 0; i -= 3) digits.insert(size_t(i), " ");
    return "1:" + digits;
}
} // namespace helm::charts
