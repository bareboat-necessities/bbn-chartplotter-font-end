#include "app/helm.hpp"
#include "app/launch.hpp"

#include <chart_api/chart/console.hpp>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

int main(int argc, char** argv) try {
#ifndef CHART_API_CHART_CAMERA_ONLY
    chart_api::chart::initializeRuntime();
#endif
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    auto launch = helm::parseLaunch(args);
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    if (SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    struct Cleanup {
        ~Cleanup() { SDL_Quit(); }
    } cleanup;
    unsigned flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
#ifndef CHART_API_CHART_CAMERA_ONLY
    const bool checkVulkan = launch.vulkanSmoke;
    if (!launch.smoke) flags |= SDL_WINDOW_VULKAN;
    if (checkVulkan) std::fputs("Creating SDL Vulkan window\n", stderr);
#endif
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("BBN Chartplotter Front End", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 800,
                         480, flags),
        SDL_DestroyWindow);
    if (!window) throw std::runtime_error(SDL_GetError());
    SDL_SetWindowMinimumSize(window.get(), 360, 480);
    std::unique_ptr<char, decltype(&SDL_free)> dir(SDL_GetPrefPath("BBN", "Chartplotter"), SDL_free);
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (checkVulkan) std::fputs("Starting chart engine and Vulkan renderer\n", stderr);
#endif
    helm::Helm app(window.get(),
                   dir ? std::filesystem::path(reinterpret_cast<const char8_t*>(dir.get())) / "mode"
                       : std::filesystem::path{},
                   std::move(launch.storage), launch.radar);
#ifndef CHART_API_CHART_CAMERA_ONLY
    if (checkVulkan) {
        SDL_Event key{};
        key.type = SDL_KEYDOWN;
        key.key.keysym.sym = SDLK_1;
        if (!app.handle(key) || app.layout().chart.empty()) return 1;
        std::fputs("Rendering chart workspace\n", stderr);
        app.render();
        std::fputs("Closing chart engine\n", stderr);
        return 0;
    }
    if ((flags & SDL_WINDOW_VULKAN) && !launch.demo) {
        const char* gps = std::getenv("BBN_GPSD");
        app.startGps(gps ? gps : "");
    }
#endif
    app.render();
    if (launch.smoke) return 0;
    for (;;) {
        SDL_Event event;
        const int timeout = app.timeout();
        if (SDL_WaitEventTimeout(&event, timeout)) {
            do {
                if (!app.handle(event)) return 0;
            } while (SDL_PollEvent(&event));
        } else if (timeout < 0) {
            throw std::runtime_error(SDL_GetError());
        }
        app.render();
    }
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
