/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "ui/status.hpp"
#include <uwd/controls/button.hpp>
#include <algorithm>
#include <cmath>
#include <format>

namespace helm {
using namespace uwd;
namespace {
using traffic::Track;
std::string range(const Track& t) {
    const auto& e = t.estimate;
    if (!e.range) return t.report->rangeM ? "Radar " + distanceScale().text(*t.report->rangeM / 1852, 2) : "No range";
    auto out = distanceScale().text(*e.range / 1852, 2);
    if (e.bearing) out += std::format("  {:03.0f}°T", *e.bearing);
    return out;
}
std::string approach(const Track& t) {
    const auto& a = t.estimate.approach;
    if (!a.seconds) return std::string(traffic::description(a.reason));
    return std::format("CPA {}  ·  {:.1f} min", distanceScale().text(*a.distance / 1852, 2), *a.seconds / 60);
}
std::string title(const Track& t) {
    const auto& r = *t.report;
    auto name = r.ais ? r.ais->name : r.id.scanner;
    return name.empty() ? r.id.label() : r.id.label() + "  " + name;
}
std::string age(double seconds) {
    if (!std::isfinite(seconds)) return "Age unknown";
    if (seconds >= 120) return std::format("{:.0f} min ago", seconds / 60);
    return std::format("{:.0f} s ago", seconds);
}
std::string motion(const Track& t) {
    const auto& r = *t.report;
    const auto course = r.id.radar() ? r.courseDeg : t.course;
    const auto heading = r.id.radar() ? r.headingDeg : t.heading;
    return std::format("SOG {}   COG {}   HDG {}",
        r.speedKn ? speedScale().text(*r.speedKn) : "—",
        course ? std::format("{:.0f}°T", *course) : "—",
        heading ? std::format("{:.0f}°T", *heading) : "—");
}
Color status(const Track& track, const Theme& t) {
    return track.danger() >= 3 ? t.red : track.danger() || track.state == traffic::State::lost ? t.amber : t.blue;
}
}
#ifndef CHART_API_CHART_CAMERA_ONLY
// A vessel on the card of a tap. The card reads it again with every frame.
std::pair<charts::Sighting, Level> Helm::trafficSighting(const traffic::Identity& id) const {
    charts::Sighting out;
    out.rank = charts::Rank::traffic;
    const auto found = trafficLayer.contacts.tracks.find(id);
    if (found == trafficLayer.contacts.tracks.end()) {
        out.title = id.label();
        out.note = tr("No longer received");
        return {out, Level::warning};
    }
    const auto& t = found->second;
    const auto& r = *t.report;
    out.title = r.ais && !r.ais->name.empty() ? r.ais->name : id.label();
    out.note = r.type().empty() ? t.summary() : r.beacon == traffic::Beacon::none ? r.type() + " · " + t.summary() : t.summary();
    const auto& a = t.estimate.approach;
    out.facts.emplace_back("", range(t) + (a.seconds ? "  ·  " + approach(t) : ""));
    return {out, t.danger() >= 3 ? Level::failure : t.danger() || t.state == traffic::State::lost ? Level::warning : Level::info};
}
#endif

void Helm::openTraffic() {
    trafficDetails = trafficMore = false;
    trafficOffset = 0;
    overlap.clear();
    trafficChanged = true;
    nextTraffic = {};
    open(Panel::traffic);
}

void Helm::addTraffic() {
    const auto body = area.body;
    const float w = std::min(body.width - 12, 660.f), h = std::min(body.height - 8, 564.f);
    const float x = middle(body).x - w / 2, y = middle(body).y - h / 2;
    const int count = std::max(1, int((h - 132) / 54));
    auto& contacts = trafficLayer.contacts;
    auto button = [&](std::string label, float row, int i, int n, auto action) {
        auto& control = ui.add<Button>(label);
        control.set_bounds({x + i * w / n + 3, y + row, w / n - 6, 48});
        control.on_tap = [this, action] {
            action();
            trafficChanged = true;
            nextTraffic = {};
            ui.invalidate();
        };
    };
    auto close = [this] { open(Panel::none); };
    if (trafficDetails) {
        ui.add<Illustration>([this, &contacts](Painter& p, Rect b, const Theme& theme) {
            p.box(b, 10, theme.panel, theme.border, 1);
            const auto* t = contacts.selection();
            const float step = (b.height - 62) / 10;
            auto line = [&](int i, std::string text, Color ink, float size = 15) {
                p.text(text, {middle(b).x, b.y + 5 + (i + .5f) * step}, size, ink,
                       Align::center, i < 2, b.width - 14);
            };
            if (!t) {
                line(0, contacts.selected ? contacts.selected->label() : "Contact", theme.text, 18);
                line(1, "Expired · monitoring unavailable", theme.amber);
                return;
            }
            const auto& r = *t->report;
            line(0, title(*t), theme.text, 18);
            line(1, t->summary() + "  ·  " + age(t->age), status(*t, theme), 17);
            if (trafficMore) {
                if (r.ais) {
                    const auto& d = r.ais->details;
                    line(2, std::format("{} · {} · Source {}", r.type(), r.ais->remote ? "Remote" : "Local",
                                        d.positionSource), theme.text);
                    line(3, std::format("Call sign {}  ·  IMO {}", d.callSign.empty() ? "—" : d.callSign,
                                        d.imo ? std::to_string(*d.imo) : "—"), theme.text);
                    line(4, "Destination  " + (d.destination.empty() ? "—" : d.destination), theme.text);
                    line(5, std::format("Nav status {}  ·  Accuracy {}",
                              d.status ? std::to_string(*d.status) : "—",
                              d.highAccuracy ? (*d.highAccuracy ? "high" : "low") : "unknown"), theme.text);
                    line(6, d.lengthM && d.beamM ? std::format("{:.1f} m × {:.1f} m", *d.lengthM, *d.beamM) :
                         "Dimensions unavailable", theme.text);
                    line(7, "Safety  " + (d.safety.empty() ? "—" : d.safety), theme.amber);
                } else {
                    line(2, r.id.provider, theme.text);
                    line(3, r.id.scanner + " · " + r.id.channel, theme.text);
                    line(4, std::format("Session {} · Track {}", r.id.generation, r.id.track), theme.text);
                    line(5, traffic::providerSummary(r), theme.amber);
                    line(6, r.providerUtcMs ? std::format("Provider time  {} ms UTC", *r.providerUtcMs)
                                             : "Provider time unavailable", theme.text);
                    if (r.bearingDeg) line(7, std::format("Radar bearing {:.1f}°", *r.bearingDeg), theme.text);
                }
                line(8, std::format("History  {} points · vector 6 min", r.trail.size()), theme.muted);
                const auto scale = distanceScale();
                line(9, std::format("Close {}  ·  CPA {} / {:.0f} min", scale.text(contacts.limits.close / 1852, 2),
                    scale.text(contacts.limits.cpa / 1852, 2), contacts.limits.horizon / 60), theme.muted);
                return;
            }
            line(2, range(*t), theme.text, 20);
            line(3, r.position ? std::format("{:.5f}°   {:.5f}°", r.position->latitude, r.position->longitude)
                               : "No chart position", theme.text);
            line(4, motion(*t), theme.text);
            if (r.beacon != traffic::Beacon::none) {
                line(5, std::string(traffic::label(t->state)) + " · Last known report", theme.muted);
                line(6, "Received safety text", theme.muted);
                line(7, r.ais->details.safety.empty() ? "—" : r.ais->details.safety, theme.amber, 17);
                line(8, "Receive only · MOB mark unchanged", theme.text);
            } else {
                line(5, "Local  ·  " + approach(*t), status(*t, theme), 17);
                line(6, r.ais ? r.type() + (r.ais->remote ? " · Remote" : " · Local") :
                                 traffic::providerSummary(r), theme.text);
                if (r.ais && !r.ais->details.safety.empty()) line(7, r.ais->details.safety, theme.amber);
                line(8, "Experimental · Verify independently", theme.muted);
            }
            if (overlap.size() > 1) line(9, std::format("{} contacts here · Next to cycle", overlap.size()), theme.muted);
            else if (model.replay) line(9, "REPLAY", theme.amber);
        }).set_bounds({x, y, w, h});
        const int n = overlap.size() > 1 ? 5 : 4;
        button("List", h - 53, 0, n, [this] { trafficDetails = false; overlap.clear(); });
        button(trafficMore ? "Back" : "More", h - 53, 1, n, [this] { trafficMore = !trafficMore; });
        button("Locate", h - 53, 2, n, [this, &contacts] {
            const auto* t = contacts.selection();
            if (!t || !t->report->position || t->state == traffic::State::expired) return;
            const auto& p = *t->report->position;
            if (t->report->id.radar() && scope && model.page == Page::radar) {
                if (scope->view == radar::ViewMode::scope) scope->view = radar::ViewMode::overlay;
                open(Panel::none);
            } else show(Page::chart);
            follow = false;
            (void)engine->actions().centerOn({p.latitude, p.longitude});
        });
        if (n == 5) button("Next", h - 53, 3, n, [this, &contacts] {
            std::rotate(overlap.begin(), overlap.begin() + 1, overlap.end());
            contacts.selected = overlap.front();
            trafficMore = false;
        });
        button("Close", h - 53, n - 1, n, close);
        return;
    }

    // Refresh rows against a single sorted snapshot. Retain identities across
    // pointer-down and pointer-up so new reports cannot redirect a tap.
    auto rows = std::make_shared<std::vector<traffic::Identity>>();
    auto buttons = std::make_shared<std::vector<HelmButton*>>();
    ui.add<Illustration>([=, this, &contacts](Painter& p, Rect b, const Theme& t) {
        p.box(b, 10, t.panel, t.border, 1);
        const auto list = contacts.list(trafficFilter, trafficOrder);
        if (std::ranges::none_of(*buttons, [](auto* button) { return button->pressed(); })) {
            while (trafficOffset && trafficOffset >= list.size()) trafficOffset -= std::min(trafficOffset, size_t(count));
            rows->clear();
            for (size_t i = trafficOffset; i < list.size() && rows->size() < size_t(count); ++i)
                rows->push_back(list[i]->report->id);
        }
        auto text = std::format("Traffic{}   ·   {}–{} / {}", model.replay ? "  REPLAY" : "",
            rows->empty() ? 0 : trafficOffset + 1, trafficOffset + rows->size(), list.size());
        p.text(text, {middle(b).x, b.y + 17}, 17, t.text, Align::center, true, b.width - 10);
        if (list.empty()) p.text("No matching contacts", middle(b), 16, t.muted);
    }).set_bounds({x, y, w, h});
    constexpr const char* filters[] = {"All sources", "AIS only", "Radar only"};
    constexpr const char* order[] = {"Danger", "Range", "TCPA"};
    button(filters[int(trafficFilter)], 33, 0, 3, [this] {
        trafficFilter = traffic::Filter((int(trafficFilter) + 1) % 3);
        trafficOffset = 0;
    });
    button(order[int(trafficOrder)], 33, 1, 3, [this] {
        trafficOrder = traffic::Order((int(trafficOrder) + 1) % 3);
        trafficOffset = 0;
    });
    button("Close", 33, 2, 3, close);
    for (size_t i = 0; i < size_t(count); ++i) {
        auto& row = ui.add<HelmButton>(std::format("Contact {}", i + 1),
            [rows, i, &contacts](Painter& p, Rect b, const Theme& theme) {
                if (i >= rows->size()) return;
                auto found = contacts.tracks.find((*rows)[i]);
                if (found == contacts.tracks.end()) return;
                const auto& t = found->second;
                const auto ink = status(t, theme);
                const bool selected = contacts.selected == found->first;
                p.box(b.inset(1), 6, theme.face, selected ? theme.blue : theme.border, selected ? 2 : 1);
                const float half = b.width / 2 - 12;
                p.text(title(t), {b.x + 9, b.y + 16}, 15, theme.text, Align::left, true, half);
                p.text(t.summary(), {b.x + 9, b.y + 37}, 14, ink, Align::left, true, half);
                p.text(range(t), {b.right() - 9, b.y + 16}, 15, theme.text, Align::right, true, half);
                p.text(t.report->beacon == traffic::Beacon::none ? approach(t) : age(t.age),
                       {b.right() - 9, b.y + 37}, 14, theme.muted, Align::right, false, half);
            }, [rows, i, this, &contacts] {
                if (i >= rows->size()) return;
                contacts.selected = (*rows)[i];
                trafficDetails = trafficChanged = true;
                trafficMore = false;
                nextTraffic = {};
            });
        buttons->push_back(&row);
        row.set_bounds({x + 3, y + 82 + 54 * i, w - 6, 54});
    }
    button("Previous", h - 51, 0, 2, [this, count] { trafficOffset -= std::min(trafficOffset, size_t(count)); });
    button("Next", h - 51, 1, 2, [this, count] { trafficOffset += count; });
}
}
