/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "app/helm.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace helm {
using namespace uwd;

// The line about open water belongs to a place that moves away.
void Helm::dropLine() {
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (query.shown == Query::Shown::line) closeQuery();
#endif
}

void Helm::orient(double rotation, double tilt) {
    dropLine();
    const auto center = middle(area.chart);
    engine->actions().orient(rotation, tilt, {center.x, center.y});
    engine->processEvents();
    ui.invalidate();
}

void Helm::orientDrag(Point motion) {
    orient(180.0 * motion.x / area.chart.width, -90.0 * motion.y / area.chart.height);
}

void Helm::press(Point at, Uint32 time) {
    gesture.start = at;
    gesture.pressed = time;
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (canQuery()) gesture.held = gpsd::Clock::now();
#endif
}

// A finger that went up without a drag. The events tell how long it was down, even if a frame took long.
void Helm::release(Point at, [[maybe_unused]] Uint32 time) {
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (gesture.held && time - gesture.pressed >= Uint32(holdTime.count())) return openHere(at);
#endif
    tapChart(at);
}

void Helm::chartTouch(const SDL_TouchFingerEvent& event) {
    auto& fingers = gesture.fingers;
    if (event.touchId == SDL_MOUSE_TOUCHID || !std::isfinite(event.x) || !std::isfinite(event.y) ||
        (event.windowID && event.windowID != SDL_GetWindowID(window)) ||
        (!fingers.empty() && gesture.device != event.touchId))
        return;

    const Point p{event.x * ui.bounds().width, event.y * ui.bounds().height};
    const auto finger = std::ranges::find(fingers, event.fingerId, &Finger::id);
    if (event.type == SDL_FINGERDOWN) {
        if (finger != fingers.end() || !area.chart.contains(p)) return;
        gesture.device = event.touchId;
        gesture.button = 0;
        if (fingers.empty()) press(p, event.timestamp);
        else gesture.start.reset(), gesture.held.reset();
        fingers.push_back({event.fingerId, p});
        return;
    }
    if (finger == fingers.end()) return;
    if (event.type == SDL_FINGERUP) {
        fingers.erase(finger);
        if (gesture.start && std::hypot(p.x - gesture.start->x, p.y - gesture.start->y) <= 12) release(p, event.timestamp);
        gesture.start.reset();
        gesture.held.reset();
        return;
    }

    const Point previous = std::exchange(finger->position, p);
    if (fingers.size() == 1) {
        const Point from = gesture.start.value_or(previous);
        if (gesture.start && std::hypot(p.x - from.x, p.y - from.y) <= 12) return;
        gesture.start.reset();
        gesture.held.reset();
        pan({p.x - from.x, p.y - from.y});
    } else if (fingers.size() == 2) {
        // Keep the chart point under the moving midpoint throughout a pinch.
        const auto other = fingers[finger == fingers.begin() ? 1 : 0].position;
        const double before = std::hypot(previous.x - other.x, previous.y - other.y);
        const double after = std::hypot(p.x - other.x, p.y - other.y);
        const double ratio = before > 8 && after > 8 ? before / after : 1;
        if (previous != p) follow = false;
        if (ratio != 1) awaitingFirstFix = false;
        dropLine();
        engine->actions().transform(ratio, {(previous.x + other.x) / 2, (previous.y + other.y) / 2},
                                           {(p.x + other.x) / 2, (p.y + other.y) / 2});
        engine->processEvents();
        ui.invalidate();
    } else if (finger < fingers.begin() + 3) {
        // Each SDL event moves one third of the three-finger centroid.
        orientDrag({(p.x - previous.x) / 3, (p.y - previous.y) / 3});
    }
}

// Depot gets first refusal on every contact. Only start gestures on exposed chart pixels.
void Helm::chartInput(const SDL_Event& event) {
    if (hidden || area.chart.empty() || model.panel != Panel::none) return;
    switch (event.type) {
    case SDL_FINGERDOWN:
    case SDL_FINGERMOTION:
    case SDL_FINGERUP: chartTouch(event.tfinger); break;
    case SDL_MOUSEBUTTONDOWN: {
        const auto& e = event.button;
        const Point p{float(e.x), float(e.y)};
        if (e.which != SDL_TOUCH_MOUSEID && gesture.fingers.empty() && !gesture.button &&
            (e.button == SDL_BUTTON_LEFT || e.button == SDL_BUTTON_RIGHT) && area.chart.contains(p)) {
            gesture.button = e.button;
            gesture.mouse = p;
            if (e.button == SDL_BUTTON_LEFT) press(p, e.timestamp);
        }
        break;
    }
    case SDL_MOUSEBUTTONUP:
        if (event.button.which != SDL_TOUCH_MOUSEID && event.button.button == gesture.button) {
            if (gesture.start && std::hypot(event.button.x - gesture.start->x, event.button.y - gesture.start->y) <= 5)
                release(*gesture.start, event.button.timestamp);
            gesture.button = 0;
            gesture.start.reset();
            gesture.held.reset();
        }
        break;
    case SDL_MOUSEMOTION: {
        const auto& e = event.motion;
        if (e.which == SDL_TOUCH_MOUSEID || !gesture.button || !(e.state & SDL_BUTTON(gesture.button))) break;
        const Point p{float(e.x), float(e.y)};
        const Point delta{p.x - gesture.mouse.x, p.y - gesture.mouse.y};
        if (gesture.start && std::hypot(delta.x, delta.y) <= 5) break;
        gesture.start.reset();
        gesture.held.reset();
        gesture.mouse = p;
        if (gesture.button == SDL_BUTTON_RIGHT)
            orientDrag(delta);
        else
            pan(delta);
        break;
    }
    case SDL_MOUSEWHEEL: {
        const auto& e = event.wheel;
        if (e.which == SDL_TOUCH_MOUSEID || !gesture.fingers.empty()) break;
#if SDL_VERSION_ATLEAST(2, 26, 0)
        const Point p{float(e.mouseX), float(e.mouseY)};
#else
        int x, y;
        SDL_GetMouseState(&x, &y);
        const Point p{float(x), float(y)};
#endif
        const double steps = (e.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1) * e.preciseY;
        if (steps && area.chart.contains(p) && !ui.covers(p)) zoom(std::exp2(steps * .25), p);
        break;
    }
    }
}
} // namespace helm
