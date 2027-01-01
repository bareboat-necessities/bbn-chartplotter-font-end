/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "app/helm.hpp"
#include "app/launch.hpp"
#ifndef CHART_API_CHART_CAMERA_ONLY
#include "ui/boat_setup.hpp"
#endif

#include <chart_api/chart/console.hpp>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
constexpr int reopenSettings = 2, resumeWatch = 3;
// Release the live renderer, connections and SDL window before entering setup.
// Chart storage and startup view changes apply to a fresh engine session.
int run(const helm::Launch& launch) {
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    if (SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    struct Cleanup {
        ~Cleanup() { SDL_Quit(); }
    } cleanup;
    unsigned flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    SDL_Rect bounds{0, 0, 800, 480};
    if (launch.fullscreen) {
        flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
        // On X11 without a window manager, SDL can keep the requested window size.
        if (SDL_GetDisplayBounds(0, &bounds)) throw std::runtime_error(SDL_GetError());
    }
#ifndef CHART_API_CHART_CAMERA_ONLY
    const bool checkVulkan = launch.vulkanSmoke;
    if (!launch.smoke) flags |= SDL_WINDOW_VULKAN;
    if (checkVulkan) std::fputs("Creating SDL Vulkan window\n", stderr);
#endif
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("BBN Chartplotter Front End", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         bounds.w, bounds.h, flags),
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
                   launch);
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
    if ((flags & SDL_WINDOW_VULKAN) && !launch.demo && launch.replay.empty()) {
        const char* gps = std::getenv("BBN_GPSD");
        const char* device = std::getenv("BBN_GPSD_DEVICE");
        app.startGps(gps ? gps : "", device ? device : "");
    }
#endif
    app.render();
    if (launch.smoke) return 0;
    for (;;) {
        SDL_Event event;
        // Cap the wait independently of rendering deadlines and bound
        // event draining so a sustained stream cannot starve monitoring.
        const int wait = app.timeout();
        const int timeout = wait < 0 ? 250 : std::min(250, wait);
        unsigned budget = 64;
        if (SDL_WaitEventTimeout(&event, timeout)) {
            do {
                const bool running = app.handle(event);
                if ((!running || app.settingsRequested()) && app.prepareToClose()) {
                    if (!running) return 0;
#ifndef CHART_API_CHART_CAMERA_ONLY
                    if (app.anchorWatch().guard()) return resumeWatch;
#endif
                    return reopenSettings;
                }
            } while (--budget && SDL_PollEvent(&event));
        }
        app.monitor();
        app.render();
    }
}
} // namespace

int main(int argc, char** argv) try {
#ifndef CHART_API_CHART_CAMERA_ONLY
    chart_api::chart::initializeRuntime();
#endif
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    auto launch = helm::parseLaunch(args);
    SDL_SetMainReady();
#ifdef CHART_API_CHART_CAMERA_ONLY
    return run(launch);
#else
    namespace setup = chart_api::chart::setup;
    if (!launch.profile || launch.smoke || launch.vulkanSmoke) return run(launch);
    auto& profile = *launch.profile;
    chart_api::chart::JobRequest request;
    request.configuration.storage = launch.storage;
    setup::Overrides flags{.directory = launch.packsOverride};
    const char* chartFile = std::getenv("BBN_CHART_FILE");
    const bool skip = launch.skipSetup || launch.demo || !launch.replay.empty() || (chartFile && *chartFile);
    int step = setup::initialStep(profile, request, flags, launch.setup, skip);
    bool interrupted = false;
    for (;;) {
        if (step >= 0 && !setup::boatWizard(profile, request, flags, step)) {
            // Cancelling the standalone wizard must not exit an armed helm.
            if (!interrupted) return 0;
            profile = setup::Profile::read(profile.file);
        }
        if (profile.complete() && !flags.directory)
            launch.storage.packDirectory = setup::path(profile.data.at("storage").value("packDirectory", ""));
        const int result = run(launch);
        interrupted = result == resumeWatch;
        if (!interrupted && result != reopenSettings) return result;
        // The chart manager can record agreement to NOAA terms while the helm is running.
        profile = setup::Profile::read(profile.file);
        step = profile.complete() ? setup::settingsPage : setup::startPage;
    }
#endif
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
