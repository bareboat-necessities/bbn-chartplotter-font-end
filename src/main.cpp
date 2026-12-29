#include <SDL.h>
#include <chart_api/chart/chartplotter.hpp>
#include <uwd/painter.hpp>
#include <uwd/software_renderer.hpp>

#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
constexpr int width = 960, height = 600;

void draw(SDL_Window* window, double metersPerPixel) {
    using namespace uwd;
    DrawList list;
    list.begin(width, height);
    Painter p(list, default_font());
    p.box({0, 0, width, height}, 0, rgb(0x102937));
    p.box({0, 0, width, 64}, 0, rgb(0x091c28));
    p.text("BBN Chartplotter", {28, 32}, 22, rgb(0xffffff), Align::left, true);
    p.text("OFFLINE", {932, 32}, 15, rgb(0x70dbc5), Align::right);
    p.icon(Icon::chart, {440, 222, 80, 80}, rgb(0x70dbc5));
    p.text("No chart loaded", {480, 337}, 28, rgb(0xffffff));
    char scale[64];
    std::snprintf(scale, sizeof scale, "Camera scale   %.2f m/px", metersPerPixel);
    p.text(scale, {480, 382}, 18, rgb(0xa6c7d7));
    p.text("+ / -   Zoom       Esc   Quit", {480, 560}, 16, rgb(0xa6c7d7));

    std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> frame(
        SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_RGBA32), SDL_FreeSurface);
    if (!frame) throw std::runtime_error(SDL_GetError());
    render_software(list, default_font(), {static_cast<Uint8*>(frame->pixels), width, height,
                                           static_cast<std::size_t>(frame->pitch)});
    if (SDL_BlitSurface(frame.get(), nullptr, SDL_GetWindowSurface(window), nullptr) ||
        SDL_UpdateWindowSurface(window))
        throw std::runtime_error(SDL_GetError());
}
} // namespace

int main(int argc, char** argv) try {
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    if (SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    struct Cleanup { ~Cleanup() { SDL_Quit(); } } cleanup;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("BBN Chartplotter Front End", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         width, height, 0), SDL_DestroyWindow);
    if (!window) throw std::runtime_error(SDL_GetError());

    chart_api::chart::EngineOptions options;
    options.network.offline = true;
    auto engine = chart_api::chart::Engine::create(options).value();
    engine->start().value();
    engine->rendering().resize({{width, height}, {width, height}}).value();
    draw(window.get(), engine->rendering().metersPerPixel());
    if (argc == 2 && std::string_view(argv[1]) == "--smoke-test") return 0;
    for (;;) {
        SDL_Event event;
        if (!SDL_WaitEvent(&event)) throw std::runtime_error(SDL_GetError());
        if (event.type == SDL_QUIT) return 0;
        if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_EXPOSED)
            draw(window.get(), engine->rendering().metersPerPixel());
        if (event.type != SDL_KEYDOWN) continue;
        const auto key = event.key.keysym.sym;
        if (key == SDLK_ESCAPE) return 0;
        if (key == SDLK_PLUS || key == SDLK_EQUALS || key == SDLK_MINUS) {
            engine->actions().zoomAt({width / 2, height / 2}, key == SDLK_MINUS ? 0.5 : 2.0);
            engine->processEvents();
            draw(window.get(), engine->rendering().metersPerPixel());
        }
    }
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
