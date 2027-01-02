/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// Drives the helm the way a person does: fingers, mouse and keys on a real window.
#pragma once

#include "app/helm.hpp"
#include "ui/status.hpp"
#include <cmath>
#include <stdexcept>
#include <string>

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition))                                                                                    \
            throw std::runtime_error("line " + std::to_string(__LINE__) + " failed: " #condition);           \
    } while (false)

namespace helm {
// The few internals that tests may reach.
struct TestAccess {
    static chart::Engine& engine(Helm& app) { return *app.engine; }
};

struct Fixture {
    SDL_Window* window;
    Helm app{window, "test-mode"};

    void key(SDL_Keycode code, bool repeat = false) {
        SDL_Event event{};
        event.type = SDL_KEYDOWN;
        event.key.keysym.sym = code;
        event.key.repeat = repeat;
        CHECK(app.handle(event));
    }

    void mouse(Uint32 type, int x, int y, Uint32 ageMs = 0, Uint8 button = SDL_BUTTON_LEFT) {
        SDL_Event event{};
        event.type = type;
        event.common.timestamp = SDL_GetTicks() - ageMs;
        if (type == SDL_MOUSEMOTION) {
            event.motion.state = SDL_BUTTON(button);
            event.motion.x = x;
            event.motion.y = y;
        } else {
            event.button.button = button;
            event.button.x = x;
            event.button.y = y;
        }
        CHECK(app.handle(event));
    }

    void click(int x, int y) {
        mouse(SDL_MOUSEBUTTONDOWN, x, y);
        mouse(SDL_MOUSEBUTTONUP, x, y);
    }

    void touch(Uint32 type, float x, float y, SDL_FingerID id = 1, Uint32 ageMs = 0) {
        SDL_Event event{};
        event.type = type;
        event.tfinger.timestamp = SDL_GetTicks() - ageMs;
        event.tfinger.windowID = SDL_GetWindowID(window);
        event.tfinger.fingerId = id;
        event.tfinger.touchId = 2;
        event.tfinger.x = x;
        event.tfinger.y = y;
        CHECK(app.handle(event));
    }

    const uwd::Widget* find(std::string_view label, const uwd::Container* root = nullptr) {
        if (!root) {
            app.render();
            root = &app.controls();
        }
        for (const auto& child : root->children()) {
            if (child->readout() == label) return child.get();
            if (auto group = dynamic_cast<const uwd::Container*>(child.get()))
                if (auto match = find(label, group)) return match;
        }
        return nullptr;
    }
    // The first widget whose text starts like this.
    const uwd::Widget* starting(std::string_view label, const uwd::Container* root = nullptr) {
        if (!root) {
            app.render();
            root = &app.controls();
        }
        for (const auto& child : root->children()) {
            if (child->readout().starts_with(label)) return child.get();
            if (auto group = dynamic_cast<const uwd::Container*>(child.get()))
                if (auto match = starting(label, group)) return match;
        }
        return nullptr;
    }
    std::string text(std::string_view label) {
        const auto* widget = starting(label);
        return widget ? std::string(widget->readout()) : "";
    }
    // What the chart says itself: the worst problem and the depth unit.
    const uwd::Widget* notice() {
        app.render();
        for (const auto& child : app.controls().children())
            if (dynamic_cast<const ChartNotice*>(child.get())) return child.get();
        return nullptr;
    }
    // The button that covers part of it, if any.
    std::string covered() {
        const auto* widget = notice();
        CHECK(widget);
        const auto a = widget->bounds();
        for (const auto& child : app.controls().children()) {
            const auto b = child->bounds();
            if (child.get() != widget && dynamic_cast<const uwd::Control*>(child.get()) && a.x < b.right() &&
                b.x < a.right() && a.y < b.bottom() && b.y < a.bottom())
                return std::string(child->readout());
        }
        return {};
    }
    // Move one finger in window pixels.
    void finger(Uint32 type, uwd::Point at, SDL_FingerID id = 1) {
        int w, h;
        SDL_GetWindowSize(window, &w, &h);
        touch(type, at.x / float(w), at.y / float(h), id);
    }
    void swipe(uwd::Point from, uwd::Point to) {
        finger(SDL_FINGERDOWN, from);
        for (int i = 1; i <= 8; ++i)
            finger(SDL_FINGERMOTION, {std::lerp(from.x, to.x, i / 8.f), std::lerp(from.y, to.y, i / 8.f)});
        finger(SDL_FINGERUP, to);
    }
    void tap(uwd::Point at) {
        finger(SDL_FINGERDOWN, at);
        finger(SDL_FINGERUP, at);
    }
    void tap(std::string_view label) {
        auto button = find(label);
        if (!button)
            throw std::runtime_error("Missing " + std::string(label) + " on page " + std::to_string(int(app.state().page)) +
                                     ", panel " + std::to_string(int(app.state().panel)));
        auto b = button->bounds();
        CHECK(b.height >= 48 && b.width >= 48);
        int w,h;
        SDL_GetWindowSize(window, &w, &h);
        const float x = (b.x + b.width/2)/w, y = (b.y + b.height/2)/h;
        CHECK(x>0 && x<1 && y>0 && y<1);
        touch(SDL_FINGERDOWN, x,y);
        touch(SDL_FINGERUP, x,y);
    }

    void resize(int width, int height) {
        SDL_SetWindowSize(window, width, height);
        SDL_Event event{};
        event.type = SDL_WINDOWEVENT;
        event.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
        CHECK(app.handle(event));
        auto minute = [] { return std::chrono::floor<std::chrono::minutes>(std::chrono::system_clock::now()); };
        const auto before = minute();
        CHECK(app.render());
        const auto* surface = SDL_GetWindowSurface(window);
        CHECK(surface && surface->w == width && surface->h == height);
        CHECK(app.layout().body.width == width);
        // A slow first frame can straddle the header's UTC minute refresh.
        // Still require an idle renderer immediately after that refresh.
        if (app.render()) {
            CHECK(before != minute());
            CHECK(!app.render());
        }
    }
};

inline void eventually(Fixture& f, auto check) {
    auto end = gpsd::Clock::now() + std::chrono::seconds(6);
    while (!check()) {
        CHECK(gpsd::Clock::now() < end);
        SDL_Delay(15);
        f.app.render();
    }
}
} // namespace helm
