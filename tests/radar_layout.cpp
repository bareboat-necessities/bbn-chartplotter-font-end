#include "app/helm.hpp"
#include <chart_api/chart/console.hpp>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace helm;
#define CHECK(x)                                                                                                   \
    do {                                                                                                           \
        if (!(x)) throw std::runtime_error(#x);                                                                    \
    } while (false)
int main(int argc, char **argv) {
#ifndef CHART_API_CHART_CAMERA_ONLY
    chart_api::chart::initializeRuntime();
#endif
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    CHECK(!SDL_Init(SDL_INIT_VIDEO));
    struct Quit {
        ~Quit() { SDL_Quit(); }
    } quit;
    bool live = argc > 1;
    unsigned flags = live ? SDL_WINDOW_VULKAN : SDL_WINDOW_HIDDEN;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> win(SDL_CreateWindow("Radar", 0, 0, 800, 480, flags),
                                                                  SDL_DestroyWindow);
    CHECK(win);
    std::ofstream("test-layout-mode") << "Day";
    const bool emulator = argc > 2 && std::string_view(argv[2]) == "--emulator";
    std::ofstream("test-layout-mode.radar") << (emulator ? "http://127.0.0.1:16502\nemu0001\n0.85 1 1" : "");
    Helm app(win.get(), "test-layout-mode");
    auto send = [&](SDL_Event e) { CHECK(app.handle(e)); };
    auto click = [&](int x, int y) {
        SDL_Event e{};
        e.button.x = x;
        e.button.y = y;
        e.button.button = SDL_BUTTON_LEFT;
        e.type = SDL_MOUSEBUTTONDOWN;
        send(e);
        e.type = SDL_MOUSEBUTTONUP;
        send(e);
    };
    auto key = [&](SDL_Keycode k) {
        SDL_Event e{};
        e.type = SDL_KEYDOWN;
        e.key.keysym.sym = k;
        send(e);
    };
    auto capture = [&](std::string name) {
        for (int i = 0; i < 3; ++i) {
            app.render();
            SDL_Delay(65);
        }
        CHECK(app.state().page == Page::radar);
        if (live)
            app.snapshot(std::filesystem::path(argv[1]) / (name + ".png"));
        else
            CHECK(SDL_SaveBMP(SDL_GetWindowSurface(win.get()), (name + ".bmp").c_str()) == 0);
    };
    app.render();
    key(SDLK_4);
    if (emulator) {
        for (int i = 0; i < 25; ++i) {
            app.render();
            SDL_Delay(100);
        }
    }
    capture("radar-ppi");
    if (live) {
        click(130, 456);
        if (emulator) {
            key(SDLK_r);
            key(SDLK_PLUS);
            for (int i = 0; i < 16; ++i) {
                app.render();
                SDL_Delay(80);
            }
        }
        capture("radar-overlay");
        CHECK(!app.layout().chart.empty());
        const auto overlayWidth = app.layout().chart.width;
#ifndef CHART_API_CHART_CAMERA_ONLY
        if (!emulator) CHECK(app.radarStatus().active && app.radarStatus().rows > 0);
#endif
        click(700, 456);
        capture("radar-split");
        CHECK(app.layout().chart.width > 0 && app.layout().chart.width < overlayWidth);
        auto camera = app.view();
        click(700, 398);
        CHECK(app.view() == camera);
        click(400, 456);
    }
    click(620, 24);
    click(500, 145);
    CHECK(app.state().mode == Mode::dusk);
    capture("radar-dusk");
    click(620, 24);
    click(500, 203);
    CHECK(app.state().mode == Mode::night);
    capture("radar-night");
    SDL_SetWindowSize(win.get(), 360, 640);
    SDL_Delay(40);
    SDL_Event resize{};
    resize.type = SDL_WINDOWEVENT;
    resize.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
    send(resize);
    capture("radar-portrait");
    click(300, 566);
    capture("radar-controls");
    click(300, 280);
    capture("radar-targets");
    click(300, 520);
    click(50, 566);
    capture("radar-source");
    click(45, 24);
    CHECK(app.state().page == Page::home);
    if (live) {
        key(SDLK_1);
        key(SDLK_r);
        key(SDLK_m);
        key(SDLK_ESCAPE);
        CHECK(app.state().mark && app.state().panel == Panel::none);
        app.render();
        app.snapshot(std::filesystem::path(argv[1]) / "chart-mob.png");
        resize.window.event = SDL_WINDOWEVENT_MINIMIZED;
        send(resize);
        CHECK(!app.render() && app.timeout() == -1);
        resize.window.event = SDL_WINDOWEVENT_RESTORED;
        send(resize);
        app.render();
    }
    std::cout << "Radar layout passed\n";
}
