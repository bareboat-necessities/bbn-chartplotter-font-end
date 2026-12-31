// Optional Linux SDL benchmark. Build this same source against the previous
// helm to compare the cost of processing the same input and display schedule.
#include "app/helm.hpp"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <cstdlib>
#include <iostream>
#include <sys/resource.h>
#include <thread>
#include <vector>
int main() {
    using namespace std::chrono;
    using Clock = steady_clock;
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    if (SDL_Init(SDL_INIT_VIDEO)) return 1;
    auto* window = SDL_CreateWindow("measure", 0, 0, 800, 480, 0);
    if (!window) return 1;
    {
        helm::Launch launch;
        launch.page = helm::Page::data;
        launch.equipment.radar = false;
        helm::Helm app(window, "measure", launch);
        app.startGps("127.0.0.1:1");
        app.render();
        double cpu = std::clock();
        auto start = Clock::now();
        std::vector<double> frames, latency;
#ifdef MEASURE_SNAPSHOT
        auto previous = Clock::time_point{};
#endif
        std::cout << "ready" << std::endl;
        for (int i = 0; i < 300; ++i) {
            std::this_thread::sleep_until(start + 16ms * i);
            auto begin = Clock::now();
            SDL_Event event;
            while (SDL_PollEvent(&event))
                app.handle(event);
            if (std::getenv("BENCH_PAN") && i % 6 == 0) {
                event = {};
                event.type = SDL_KEYDOWN;
                event.key.keysym.sym = (i % 12 == 0) ? SDLK_LEFT : SDLK_RIGHT;
                app.handle(event);
            }
            bool rendered = app.render();
            auto end = Clock::now();
            if (rendered) frames.push_back(duration<double, std::milli>(end - begin).count());
#ifdef MEASURE_SNAPSHOT
            const auto& s = app.state().readings;
            if (s && s->captured > previous && s->captured <= end) {
                previous = s->captured;
                latency.push_back(duration<double, std::milli>(end - s->captured).count());
            }
#endif
        }
        rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
        auto seconds = duration<double>(Clock::now() - start).count();
        std::cout << "CPU % " << (std::clock() - cpu) / CLOCKS_PER_SEC / seconds * 100 << " peak KiB "
                  << usage.ru_maxrss << "\n";
        auto report = [](auto& values, const char* label) {
            std::sort(values.begin(), values.end());
            if (!values.empty())
                std::cout << label << " n " << values.size() << " median ms " << values[values.size() / 2]
                          << " p95 ms " << values[values.size() * 95 / 100] << '\n';
        };
        report(frames, "render");
        report(latency, "handoff");
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
}
