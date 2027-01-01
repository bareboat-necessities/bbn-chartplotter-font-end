/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "display.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <numbers>

namespace helm::radar {
#ifndef CHART_API_CHART_CAMERA_ONLY
static_assert(Radar::version == 1, "Helm requires chart_api radar contract v1");
#endif
void Display::load(std::filesystem::path path) {
    prefs = std::move(path);
    std::ifstream f(prefs);
    std::string root, id;
    float alpha;
    int orient;
    bool show;
    if (std::getline(f, root) && std::getline(f, id) && f >> alpha >> orient >> show && alpha >= 0 && alpha <= 1 &&
        orient >= 0 && orient <= 2 && (root.empty() || safeKey(id))) {
        selection = {root, id};
        if (!root.empty()) draft = root;
        opacity = alpha;
        orientation = Orientation(orient);
        rings = show;
        std::string channel;
        if (f >> channel && safeKey(channel)) splitChannel = channel;
    }
}
void Display::save() const {
    std::ofstream(prefs) << selection.root << '\n'
                         << selection.id << '\n'
                         << opacity << ' ' << int(orientation) << ' ' << rings << ' ' << splitChannel;
}
void Display::layout(uwd::Rect body) {
    chart = scope = side = {};
    footer = {0, body.bottom() + std::max(40.f, body.y * 5 / 6) - 48, body.width, 48};
    body.height = footer.y - body.y;
    const bool compact = body.width < 640;
    if (compact && view == ViewMode::split) view = ViewMode::scope;
    if (sheet == Sheet::source) {
        side = body;
        return;
    }
    if (compact) {
        if (showControls || sheet != Sheet::main) {
            // Acquisition, measurement and confirmation need a visible
            // scope and the same live channel throughout the interaction.
            body.y += 36;
            body.height -= 36;
            constexpr float controls = 7 * 48;
            if (body.height >= controls + 128) {
                side = {body.x, body.bottom() - controls, body.width, controls};
                body.height -= controls;
            } else {
                constexpr float width = 252;
                side = {body.right() - width, body.y, width, body.height};
                body.width -= width;
            }
            scope = body;
            return;
        }
        side = {0, body.bottom() - 48, body.width, 48};
        body.height -= 48;
    } else if (view == ViewMode::split && !showControls && sheet == Sheet::main) {
        side = {0, body.bottom() - 56, body.width, 56};
        body.height -= 56;
    } else {
        const float w = std::clamp(body.width * .35f, 264.f, 390.f);
        side = {body.right() - w, body.y, w, body.height};
        body.width -= w;
    }
    body.y += 36;
    body.height -= 36;
    if (view == ViewMode::split) {
        body.width = std::floor(body.width / 2);
        chart = body;
        body.x += body.width;
        scope = body;
    } else if (view == ViewMode::scope)
        scope = body;
    else
        chart = body;
}
void Display::clear(Engine &engine) {
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (!registeredId.empty()) engine.radar().release(registeredId);
    if (!symbols.empty()) (void)engine.overlays().apply({{}, std::move(symbols)});
#else
    (void)engine;
#endif
    registeredId.clear();
    symbols.clear();
    origin.reset();
    heading.reset();
    rows.clear();
    data = {};
    latest = {};
    relative = north = false;
    reason.clear();
    ack = false;
}
void Display::visibility(Engine &engine, bool active) {
    unsigned mask = 0;
    const bool split = active && !chart.empty() && view == ViewMode::split && !splitChannel.empty();
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (split && splitChannel != selection.id && !selection.root.empty()) {
        if (!secondary) secondary = std::make_unique<Display>(client.useCompass);
        secondary->companion = true;
        secondary->selection = {selection.root, splitChannel};
        secondary->view = ViewMode::overlay;
        secondary->opacity = opacity;
        secondary->rings = rings;
        secondary->chart = chart;
        secondary->visibility(engine, true);
    } else if (secondary) {
        secondary->visibility(engine, false);
        secondary.reset();
    }
#endif
    if (active) {
        if (sheet == Sheet::source)
            mask = Client::settings;
        else {
            if (!scope.empty()) mask |= Client::ppi;
            if (!chart.empty() && (view == ViewMode::overlay || (split && !secondary))) {
#ifndef CHART_API_CHART_CAMERA_ONLY
                mask |= Client::overlay;
#endif
            }
        }
    }
    if (active && !mask && sheet != Sheet::source && !selection.root.empty()) mask = Client::settings;
    if (active && !mask && selection.root.empty()) mask = Client::ppi;
    client.display(sheet == Sheet::source ? search : selection, mask);
    if (!mask || (sheet == Sheet::source && !rows.empty())) clear(engine);
    nextTick = {};
}
std::optional<GeoPosition> Display::chartOrigin(RadarTime now, bool live) const {
    const auto& channel = secondary ? *secondary : *this;
    if (chart.empty() || view == ViewMode::scope || (view == ViewMode::split && splitChannel.empty()) ||
        !channel.data.online || (live && (channel.simulated() || channel.data.source.replay)) ||
        !channel.north || !channel.origin || channel.registeredId.empty() ||
        channel.latestSlot >= channel.rows.size()) return {};
    const auto& latestRow = channel.rows[channel.latestSlot];
    if (latestRow.relativeDeadline <= now || latestRow.spoke.deadline <= now) return {};
    return channel.origin;
}

void Display::tick(Engine &engine, int mode) {
    const auto now = Clock::now();
    nextTick = now + 50ms;
    if (secondary) secondary->tick(engine, mode);
    consume(engine, mode, client.take(), now);
}

void Display::consume(Engine &engine, int mode, Update update, RadarTime now) {
    auto &next = update.state;
    if (next.source.generation != data.source.generation || next.source.id != data.source.id) {
        clear(engine);
        rows.resize(next.source.slots);
        latestSlot = 0;
        rebuild = true;
        confirmation.reset();
        if (sheet == Sheet::confirm || sheet == Sheet::zone) sheet = Sheet::main;
    }
    if (next.roots != data.roots || next.connection != data.connection || next.definitions != data.definitions ||
        next.radars != data.radars || next.authorized != data.authorized || next.online != data.online ||
        next.values != data.values || next.command != data.command ||
        next.targetsSupported != data.targetsSupported || next.nav.fixInvalid != data.nav.fixInvalid)
        rebuild = true;
    if (next.alarms != data.alarms || next.targets.size() != data.targets.size() ||
        (sheet == Sheet::targets && next.targets != data.targets))
        rebuild = true;
    if (next.alarms != data.alarms) ack = false;
    for (auto &[id, t] : next.targets.items())
        if (t.value("status", "") == "tracking" &&
            (!data.targets.contains(id) || data.targets.at(id).value("status", "") != "tracking")) {
            ack = false;
            rebuild = true;
        }
    data = std::move(next);
    const auto n = data.source.slots;
    if (!n || sheet == Sheet::source) return;
    bool resetRegistration = false;
    bool registered = north && origin;
    for (auto &batch : update.batches) {
        for (auto &obs : batch) {
            auto &r = obs.spoke;
            if (obs.relativeDeadline <= now) continue;
            obs.withdraw(data.nav);
            latest = r.received;
            latestSlot = r.angle;
            const bool valid = r.bearing && r.antenna && r.deadline > now;
            if (!valid && registered) {
                // Do not resurrect pre-loss rows if registration recovers
                // within the same batch.
                for (auto &old : rows) old.spoke.deadline = now;
                resetRegistration = true;
            }
            registered = valid;
            rows[r.angle] = std::move(obs);
        }
    }
    relative = false;
    for (auto &obs : rows) {
        if (obs.relativeDeadline <= now) {
            obs = {};
            continue;
        }
        relative = true;
        if (obs.withdraw(data.nav)) resetRegistration = true;
    }
    // Also re-evaluate the current pose when only navigation deltas arrived.
    const auto &last = rows[latestSlot];
    const auto &r = last.spoke;
    const bool wasNorth = north;
    origin.reset();
    heading.reset();
    north = false;
    if (!relative || last.relativeDeadline <= now) {
        reason = "STALE · No echoes";
    } else if (r.deadline <= now) {
        reason = "Navigation expired";
    } else if (!r.bearing) {
        reason = "No true bearing";
    } else {
        heading = (*r.bearing + n - r.angle) % n;
        north = true;
        origin = r.antenna;
        reason = origin ? "" : data.nav.fixInvalid ? "GNSS fix invalid" : "No antenna fix";
    }
    const auto power = data.power();
    if (power == "Off" || power == "Standby" || power == "Fault" || power == "Warming") {
        relative = north = false;
        origin.reset();
        reason = power;
        for (auto &obs : rows) obs = {};
    }
    if (north != wasNorth) rebuild = true;
#ifndef CHART_API_CHART_CAMERA_ONLY
    auto &service = engine.radar();
    bool show = (view == ViewMode::overlay || (view == ViewMode::split && !splitChannel.empty() && !secondary)) &&
                !chart.empty() && origin && north;
    if ((!show || resetRegistration) && !registeredId.empty()) {
        service.invalidate(registeredId, generation, reason);
        service.release(registeredId);
        registeredId.clear();
    }
    if (show) {
        RadarStyle style{true, opacity, RadarPalette(mode), 0};
        bool first = registeredId.empty();
        if (first) {
            auto s = data.source;
            static std::atomic_uint64_t nextGeneration{};
            s.generation = generation = ++nextGeneration;
            if (service.configure(s, style))
                registeredId = s.id;
            else
                reason = "Radar unavailable";
        } else
            (void)service.style(registeredId, style);
        RadarBatch batch{registeredId, generation, {}};
        auto flush = [&] {
            if (!batch.spokes.empty() && !service.submit(batch)) reason = "Registration rejected";
            batch.spokes.clear();
        };
        std::vector<Observation *> dirty;
        for (auto &obs : rows) {
            auto &r = obs.spoke;
            if (r.deadline > now && r.antenna && r.bearing && (first || !obs.submitted)) dirty.push_back(&obs);
        }
        std::ranges::sort(dirty, {}, [](auto *obs) { return obs->spoke.sequence; });
        for (auto *obs : dirty) {
            batch.spokes.push_back(obs->spoke);
            obs->submitted = true;
            if (batch.spokes.size() == Radar::maxBatch) flush();
        }
        flush();
        if (service.status(registeredId).limited) reason = "Radar resource limit";
    }
    if (!chart.empty() || !symbols.empty()) {
        OverlayBatch changes;
        auto previous = std::move(symbols);
        symbols.clear();
        auto add = [&](OverlayGeometry geometry, unsigned color) {
            DynamicOverlay obj;
            obj.id = (companion ? 80000 : 70000) + symbols.size();
            obj.geometry = std::move(geometry);
            obj.style.stroke = color;
            obj.style.lineWidthPixels = 1.4;
            obj.policy.pickable = false;
            symbols.push_back(obj.id);
            changes.upsert.push_back(std::move(obj));
        };
        if (!chart.empty() && origin && north && !secondary) {
            GeoPoint here{origin->longitude, origin->latitude};
            if (rings && show)
                for (int i = 1; i <= 4; ++i) add(OverlayCircle{here, data.range * i / 4}, 0x99496529);
            add(OverlaySymbol{here, 360. * heading.value_or(0) / n}, 0xffcc6211);
            for (auto &[key, item] : data.values.items()) {
                if (!key.starts_with("guardZone") || !item.value("enabled", false)) continue;
                if (!item.contains("value") || !item.at("value").is_number()) continue;
                double start = item.value("value", 0.), end = item.value("endValue", 0.);
                double sweep = std::fmod(end - start + 2 * std::numbers::pi, 2 * std::numbers::pi);
                for (auto field : {"startDistance", "endDistance"})
                    if (item.value(field, 0.) > 0)
                        add(OverlayCircle{here, item.at(field),
                                          360. * heading.value_or(0) / n + start * 180 / std::numbers::pi,
                                          sweep * 180 / std::numbers::pi},
                            0xff2288ff);
            }
            for (auto &[id, t] : data.targets.items()) {
                if (!t.contains("position")) continue;
                auto &p = t.at("position");
                if (!p.contains("latitude") || !p.contains("longitude")) continue;
                GeoPoint pos{p.at("longitude"), p.at("latitude")};
                auto tracking = t.value("status", "") == "tracking";
                add(OverlaySymbol{pos, 0, tracking ? OverlayGlyph::diamond : OverlayGlyph::cross}, 0xff2727cc);
                add(OverlayText{pos, "R" + id + " " + t.value("status", ""), {12, 0}}, 0xff2727cc);
            }
        }
        if (previous.size() > symbols.size())
            changes.remove.assign(previous.begin() + symbols.size(), previous.end());
        if (!changes.remove.empty() || !changes.upsert.empty()) {
            auto result = engine.overlays().apply(std::move(changes));
            if (!result || !result.value().rejected.empty()) reason = "Symbols unavailable";
        }
    }
#else
    (void)mode;
#endif
}
bool Display::simulated() const {
    return data.demo || (data.radars.contains(selection.id) &&
                         data.radars.at(selection.id).value("brand", "") == "Emulator");
}

std::string Display::status() const {
    if (!data.online) return data.connection + " · Monitoring unavailable";
    auto tag = data.source.replay ? "REPLAY" : simulated() ? "SIM" : "LIVE";
    auto age = std::chrono::duration<double>(Clock::now() - latest).count();
    char line[160];
    std::snprintf(line, sizeof line, "%s  %s  %s  Scan %.2f NM   %.1fs  %s", tag, selection.id.c_str(),
                  data.power().c_str(), data.range / 1852, latest == RadarTime{} ? 0. : age, reason.c_str());
    return secondary ? std::string(line) + "  |  " + secondary->status() : std::string(line);
}
} // namespace helm::radar
