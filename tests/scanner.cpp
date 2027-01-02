#include "app/helm.hpp"
#include <chart_api/chart/console.hpp>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace helm;
using namespace helm::alarms;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)

int main(int argc, char** argv) {
#ifndef CHART_API_CHART_CAMERA_ONLY
    chart_api::chart::initializeRuntime();
#endif
    SDL_SetMainReady();
    CHECK((argc == 2 || argc == 3) && !SDL_Init(SDL_INIT_VIDEO));
    struct Cleanup { ~Cleanup() { SDL_Quit(); } } cleanup;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Scanner", 0, 0, 800, 480, SDL_WINDOW_HIDDEN), SDL_DestroyWindow);
    CHECK(window);
    const std::string root = argv[1];
    std::ofstream("scanner-mode.radar") << root << "\nA\n0.65 1 1 B\n";
    Helm app(window.get(), "scanner-mode");
    app.startGps(argc == 3 ? argv[2] : "off");
    auto key = [&](SDL_Keycode code) {
        SDL_Event e{};
        e.type = SDL_KEYDOWN;
        e.key.keysym.sym = code;
        CHECK(app.handle(e));
        app.monitor();
    };
    auto wait = [&](auto ready) {
        auto end = SDL_GetTicks64() + 5000;
        do {
            app.monitor();
            if (ready()) return;
            SDL_Delay(10);
        } while (SDL_GetTicks64() < end);
        throw std::runtime_error("Scanner timeout");
    };
    if (argc == 3) {
        auto transition = [&](bool near) {
            std::cout << (near ? "near" : "far") << std::endl;
            wait([&] {
                unsigned count = 0;
                for (const auto& e : app.events().list())
                    if (e.event.key.condition == Condition::proximity && e.event.status == Status::active)
                        ++count;
                CHECK(count <= 2);
                return count == (near ? 2 : 0);
            });
        };
        for (auto page : {SDLK_1, SDLK_2, SDLK_3, SDLK_HOME}) {
            key(page);
            transition(true);
            transition(false);
        }
        SDL_Event e{};
        e.type = SDL_WINDOWEVENT;
        e.window.event = SDL_WINDOWEVENT_HIDDEN;
        CHECK(app.handle(e));
        transition(true);
        transition(false);
        return 0;
    }
    radar::AlarmStream replay({root, "R"}), simulation({root, "E"});
    wait([&] { return replay.take().status == radar::Monitoring::excluded &&
                       simulation.take().status == radar::Monitoring::excluded; });
    key(SDLK_4);
    const Key guard{Condition::radar, root + "/A/guard"};
    auto ringing = [&] {
        auto e = app.topAlarm();
        return e && e->event.key == guard && e->audible() && e->event.severity == Severity::danger;
    };
    wait(ringing);
    auto started = app.topAlarm()->started;
    key(SDLK_1);
    CHECK(ringing());
    key(SDLK_HOME);
    CHECK(ringing());
    SDL_Event e{};
    e.type = SDL_WINDOWEVENT;
    e.window.event = SDL_WINDOWEVENT_HIDDEN;
    CHECK(app.handle(e));
    app.monitor();
    CHECK(ringing());
    std::cout << "hidden" << std::endl;
    auto has = [&](Key k) {
        for (const auto& entry : app.events().list()) if (entry.event.key == k) return true;
        return false;
    };
    wait([&] { return has({Condition::monitoring, root + "/A"}); });
    CHECK(ringing());
    std::cout << "lost" << std::endl;
    e.window.event = SDL_WINDOWEVENT_SHOWN;
    CHECK(app.handle(e));
    wait([&] { return has({Condition::radar, root + "/A/other"}) &&
                       !has({Condition::monitoring, root + "/A"}); });
    wait([&] { return has({Condition::monitoring, root + "/B"}); });
    CHECK(has({Condition::radar, root + "/B/guard"}));
    CHECK(!has({Condition::radar, root + "/A/test512"}));
    CHECK(ringing() && app.topAlarm()->started == started);
    auto resolved = [&] {
        int n = 0;
        for (const auto& item : app.events().history())
            if (item.event.key == guard && item.event.status == Status::resolved) ++n;
        return n;
    };
    CHECK(!resolved());
    std::cout << "clear" << std::endl;
    wait([&] { return resolved() && ringing(); });
    CHECK(resolved() == 1 && has({Condition::radar, root + "/B/guard"}));
}
