/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// Drives the helm the way a person does: fingers, mouse and keys on a real window.
#pragma once

#include "app/helm.hpp"
#include "ui/status.hpp"
#include <uwd/controls/menu.hpp>
#ifndef CHART_API_CHART_CAMERA_ONLY
#include <chart_api/chart/console.hpp>
#endif
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <memory>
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
            event.motion.state = button ? SDL_BUTTON(button) : 0;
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
            if (!child->visible()) continue;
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
            if (!child->visible()) continue;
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
    void finger(Uint32 type, uwd::Point at, SDL_FingerID id = 1, Uint32 ageMs = 0) {
        int w, h;
        SDL_GetWindowSize(window, &w, &h);
        touch(type, at.x / float(w), at.y / float(h), id, ageMs);
    }
    void swipe(uwd::Point from, uwd::Point to) {
        finger(SDL_FINGERDOWN, from);
        for (int i = 1; i <= 8; ++i)
            finger(SDL_FINGERMOTION, {std::lerp(from.x, to.x, i / 8.f), std::lerp(from.y, to.y, i / 8.f)});
        finger(SDL_FINGERUP, to);
    }
    // Ends with a finger that rests, so that the page does not glide on.
    void drag(uwd::Point from, uwd::Point to) {
        finger(SDL_FINGERDOWN, from, 1, 900);
        for (int i = 1; i <= 8; ++i)
            finger(SDL_FINGERMOTION, {std::lerp(from.x, to.x, i / 8.f), std::lerp(from.y, to.y, i / 8.f)}, 1,
                   Uint32(900 - 50 * i));
        finger(SDL_FINGERUP, to);
        app.render();
    }
    // Scroll the page with a finger until all of the row shows.
    const uwd::Widget& scrollTo(std::string_view name) {
        const auto& area = app.layout().body;
        for (float way : {1.f, -1.f})
            for (int i = 0; i < 24; ++i) {
                const auto* row = starting(name);
                if (row && row->bounds().y >= area.y + 56 && row->bounds().bottom() <= area.bottom()) return *row;
                const float x = area.width * .55f, y = area.y + 62 + (area.height - 62) / 2, step = area.height * .35f;
                drag({x, y + way * step / 2}, {x, y - way * step / 2});
            }
        throw std::runtime_error("No row " + std::string(name));
    }
    // Open a page from its row in Settings.
    void setting(std::string_view name) {
        const auto b = scrollTo(std::string(name) + ":").bounds();
        tap(uwd::Point{b.x + 60, b.y + b.height / 2});
    }
    // Choose a row of the open list with a finger.
    void pick(std::string_view label) {
        app.render();
        uwd::Menu* menu{};
        for (const auto& child : app.controls().children())
            if (auto* open = dynamic_cast<uwd::Menu*>(child.get()); open && open->is_open()) menu = open;
        CHECK(menu);
        const auto area = menu->bounds();
        // Only the pointer tells where a row is.
        for (float x : {.9f, .7f, .5f, .3f, .1f})
            for (float y = area.y + 12; y < area.bottom(); y += 24) {
                const uwd::Point at{area.x + area.width * x, y};
                mouse(SDL_MOUSEMOTION, int(at.x), int(at.y), 0, 0);
                app.render();
                if (menu->readout() != label) continue;
                tap(at);
                return;
            }
        throw std::runtime_error("No choice " + std::string(label));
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

// A folder of its own for each test.
struct Folder {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
                    ("helm-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Folder() { std::filesystem::create_directories(path); }
    ~Folder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

inline bool has(std::string_view text, std::string_view part) { return text.find(part) != text.npos; }

inline gpsd::Report fix(std::chrono::milliseconds age = {}) {
    gpsd::Report report{gpsd::Status::valid};
    report.expires = gpsd::Clock::now() + gpsd::lifetime - age;
    report.fix.position = chart::GeoPosition{42.35, -71.03};
    report.fix.fix = chart::FixQuality::standard;
    return report;
}

inline void eventually(Fixture& f, auto check) {
    auto end = gpsd::Clock::now() + std::chrono::seconds(6);
    while (!check()) {
        CHECK(gpsd::Clock::now() < end);
        SDL_Delay(15);
        f.app.render();
    }
}

// Runs the tests on a plain window, or the last one on a rendered chart with "--display".
inline int runTests(int argc, char** argv, std::initializer_list<void (*)(SDL_Window*)> plain,
                    void (*display)(SDL_Window*)) try {
    CHECK(SDL_setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
    unsigned flags = SDL_WINDOW_RESIZABLE;
    const bool rendered = display && argc == 2 && std::string_view(argv[1]) == "--display";
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (rendered) {
        chart::initializeRuntime();
        flags |= SDL_WINDOW_VULKAN;
    }
#endif
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);
    struct Cleanup {
        ~Cleanup() { SDL_Quit(); }
    } cleanup;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Helm tests", 0, 0, 800, 480, flags), SDL_DestroyWindow);
    CHECK(window);
    if (rendered) display(window.get());
    else
        for (const auto test : plain) test(window.get());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
} // namespace helm
