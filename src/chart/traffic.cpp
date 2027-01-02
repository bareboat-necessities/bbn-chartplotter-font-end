/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "app/helm.hpp"
#include <chart_api/chart/coordinates.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <format>

namespace helm {
std::optional<chart::OverlayId> TrafficLayer::symbol(int32_t mmsi) const {
    auto it = symbols.find({mmsi});
    if (it == symbols.end()) return {};
    return it->second.id;
}
std::optional<int32_t> TrafficLayer::mmsi(chart::OverlayId id) const {
    auto key = identity(id);
    if (!key || key->radar()) return {};
    return key->mmsi;
}
std::optional<traffic::Identity> TrafficLayer::identity(Id id) const {
    auto it = identities.find(id);
    if (it == identities.end()) return {};
    return it->second;
}
void TrafficLayer::ingest(const vessel::TrafficUpdate& update) {
    if (update.reset) contacts.resetAis(update);
    for (const auto& change : update.changes) {
        if (change.target) contacts.receive(traffic::fromAis(change.target));
        else contacts.remove({change.mmsi});
    }
}

bool TrafficLayer::sync(Graphics& graphics, double metresPerPixel) {
    for (auto it = symbols.begin(); it != symbols.end();) {
        auto old = it++;
        auto track = contacts.tracks.find(old->first);
        if (track != contacts.tracks.end() && track->second.report->position &&
            track->second.state != traffic::State::expired) continue;
        auto& symbol = old->second;
        for (auto id : symbol.details) if (!graphics.remove(id)) return false;
        if (!graphics.remove(symbol.id)) return false;
        identities.erase(symbol.id);
        symbols.erase(old);
    }
    // Count neighbours in roughly 64-pixel cells anchored to the earth so
    // pan alone cannot resize targets. This is only a layout approximation.
    const double span = std::clamp(metresPerPixel * 64 / 111120, 1e-6, 180.);
    auto cell = [span](const traffic::GeoPoint& point) {
        const auto row = std::floor(point.latitude / span);
        const auto mid = std::clamp((row + .5) * span, -90., 90.);
        return std::pair{row, std::floor(point.longitude * std::cos(mid * std::numbers::pi / 180) / span)};
    };
    std::map<std::pair<double, double>, unsigned> density;
    if (metresPerPixel > 0 && contacts.tracks.size() > 32) {
        for (const auto& [key, t] : contacts.tracks)
            if (t.report->position && t.state != traffic::State::expired) ++density[cell(*t.report->position)];
    }
    chart::MovingTargets movement;
    unsigned annotations = 0;
    for (const auto& [key, t] : contacts.tracks) {
        const auto& r = *t.report;
        if (!r.position || t.state == traffic::State::expired) continue;
        if (!group) {
            auto created = graphics.createGroup("Traffic");
            if (!created) return false;
            group = created.value();
        }
        const bool lost = t.state == traffic::State::lost;
        const bool selected = key == contacts.selected;
        const bool dangerous = t.danger() > 1;
        const bool annotate = selected || (dangerous && annotations++ < 32);
        auto bearing = key.radar() ? std::optional<double>{} : t.heading ? t.heading : t.course;
        auto glyph = lost ? chart::OverlayGlyph::cross :
                     bearing ? chart::OverlayGlyph::arrow : chart::OverlayGlyph::diamond;
        const bool dot = !lost && !bearing && !key.radar();
        const bool compact = !selected && !dangerous && !lost && !density.empty() &&
                             density.at(cell(*r.position)) > 32;
        const bool vector = t.vectorAvailable;
        const int style = int(glyph) + (int(t.state) << 2) + (t.danger() << 5) +
                          256 * selected + 512 * annotate + 1024 * vector + 2048 * t.risk.uncertain() +
                          4096 * compact + 8192 * dot + 16384 * t.usingCourse();
        auto found = symbols.find(key);
        const auto& p = *r.position;
        if (found != symbols.end() && found->second.style == style) {
            if (found->second.last == t.report) continue;
            if (!annotate) {
                movement.update(found->second.id, {p.latitude, p.longitude}, bearing);
                found->second.last = t.report;
                continue;
            }
        }
        const auto ink = dangerous ? 0xff393ce3u : lost ? 0xff888888u :
                         selected ? 0xff31b6ffu : key.radar() ? 0xffd4b418u : 0xff39c658u;
        chart::DynamicOverlay item;
        if (dot) item.geometry = chart::OverlayPoint{p};
        else item.geometry = chart::OverlaySymbol{p, bearing.value_or(0), glyph};
        item.style.stroke = ink;
        // A contrasting interior gives COG arrows an outline, even when
        // danger or selection determines the stroke color.
        if (!lost && t.usingCourse()) item.style.fill = 0xff241b0bu;
        item.style.sizePixels = selected ? 24 : dangerous ? 20 : compact ? (dot ? 2.5 : 4) : dot ? 10 : 14;
        item.style.opacity = compact ? .7 : 1.;
        item.style.lineWidthPixels = (selected || dangerous) ? 3 : 2;
        item.policy.safetyCritical = dangerous || selected;
        item.policy.zOrder = selected ? 32 : dangerous ? 30 : 10;
        if (found != symbols.end()) {
            if (!graphics.update(found->second.id, std::move(item))) return false;
        } else {
            auto created = graphics.add(*group, std::move(item));
            if (!created) return false;
            identities.emplace(created.value(), key);
            found = symbols.emplace(key, Symbol{created.value()}).first;
        }
        auto& s = found->second;
        for (auto id : s.details) if (!graphics.remove(id)) return false;
        s.details.clear();
        auto add = [&](chart::OverlayGeometry geometry, double opacity = 1.) {
            chart::DynamicOverlay detail;
            detail.geometry = std::move(geometry);
            detail.style.stroke = ink;
            detail.style.opacity = opacity;
            detail.policy.pickable = false;
            detail.policy.zOrder = selected ? 31 : 29;
            detail.policy.collision = selected ? chart::OverlayCollision::reserve : chart::OverlayCollision::avoid;
            auto id = graphics.add(*group, std::move(detail));
            if (!id) return false;
            s.details.push_back(id.value());
            return true;
        };
        if (annotate) {
            if (!add(chart::OverlayText{p, key.label() + (t.usingCourse() ? " · COG · " : " · ") + t.summary(), {17, -18}})) return false;
            if (selected && r.trail.size() > 1 && !add(chart::OverlayPolyline{r.trail}, .65)) return false;
#ifndef CHART_API_CHART_CAMERA_ONLY
            if (vector) {
                // Six minutes at the reported ground speed. Never project true heading.
                auto end = ::chart::geodesicDirect(p, *r.courseDeg, *r.speedKn * 185.2);
                if (!add(chart::OverlayPolyline{{p, end}})) return false;
            }
#endif
        }
        s.style = style;
        s.last = t.report;
    }
    return movement.changes.empty() || graphics.submit(std::move(movement));
}

void Helm::showTraffic(const vessel::TrafficUpdate& update) {
    if (!update.reset && update.changes.empty()) return;
    trafficLayer.ingest(update);
    nextTraffic = {};
    ui.invalidate();
}
void Helm::monitorTraffic() {
    using namespace std::chrono;
    const auto now = vessel::Clock::now();
    auto& contacts = trafficLayer.contacts;
    // Use the same report identities for picking and prediction, even
    // after reopening a display with a different spoke generation.
    const traffic::Reports empty;
    auto channel = [&](const std::string& id, radar::Display* display) -> const traffic::Reports& {
        if (!scope || !liveSession || model.replay || id.empty()) return empty;
        auto it = scanners.find(scope->selection.root + "/" + id);
        if (it == scanners.end() || !it->second.targets) return empty;
        const auto& tracks = it->second.targets->tracks();
        if (display && display->sheet != radar::Sheet::source && display->data.online &&
            !display->simulated() && !display->data.source.replay && display->selection.id == id &&
            model.page == Page::radar && !hidden && model.panel != Panel::sleeping) {
            display->monitored = true;
            // The display ticks faster than the two-Hz target consumer.
            // Copy only when a new immutable snapshot has arrived.
            if (display->tracks.size() != tracks.size() ||
                (!tracks.empty() && display->tracks.front() != tracks.front())) {
                display->tracks = tracks;
                if (display->sheet == radar::Sheet::targets) display->rebuild = true;
            }
        }
        return tracks;
    };
    const auto& first = scope ? channel(scope->selection.id, &*scope) : empty;
    const auto& second = scope && scope->selection.id != scope->splitChannel
        ? channel(scope->splitChannel, scope->secondary.get()) : empty;
    if (now < nextTraffic) return;
    nextTraffic = now + milliseconds(500);
    contacts.replaceRadar(first, second);
    traffic::Motion boat;
    if (auto p = model.position()) boat.position = traffic::GeoPoint{p->longitude, p->latitude};
    boat.knots = model.speed();
    boat.courseTrue = model.course();
    uint64_t tick = duration_cast<microseconds>(now.time_since_epoch()).count();
    if (model.readings) {
        const auto& data = model.readings->data;
        if (model.replay) tick = model.readings->replayTick(vesselData.playback().position);
        auto age = [&](vessel::Q q) { return data[q].age_us(tick) / 1e6; };
        boat.positionAge = age(vessel::Q::Position);
        boat.speedAge = age(vessel::Q::SpeedOverGroundKn);
        boat.courseAge = age(vessel::Q::CourseTrueDeg);
    }
    // Never use the demo vessel as the reference for live radar returns.
    if (!model.replay && !model.gps) boat = {};
    contacts.evaluate(alarmService, boat, tick);
    if (!trafficLayer.sync(engine->overlays(), engine->rendering().metersPerPixel()))
        std::fputs("Traffic overlay update rejected\n", stderr);
    if (model.panel == Panel::traffic || !contacts.tracks.empty()) ui.invalidate();
}
void Helm::inspectTraffic(uwd::Point point) {
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (choosingAnchor) return;
#endif
    overlap.clear();
    if (!trafficLayer.contacts.tracks.empty()) {
        auto hits = engine->overlays().pick({point.x, point.y}, 14);
        if (hits) for (const auto& hit : hits.value())
            if (auto id = trafficLayer.identity(hit.id)) overlap.push_back(*id);
    }
    if (overlap.empty()) {
#ifndef CHART_API_CHART_CAMERA_ONLY
        inspectObjects(point, false);
#endif
        return;
    }
    trafficLayer.contacts.selected = overlap.front();
    trafficDetails = true;
    trafficMore = false;
    nextTraffic = {};
    open(Panel::traffic);
}
}
