#include "drawing.hpp"

#include <uwd/software_renderer.hpp>

#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace helm {
using namespace uwd;
namespace {

Layout arrange(Rect screen, Page page) {
    Layout a;
    const auto [x, y, w, h] = screen;
    a.scale = std::clamp(std::min(w / 800, h / 480), 1.f, 1.6f);
    const float s = a.scale;
    a.compact = w < 640;
    a.portrait = h > w || w < 570;
    a.modeButton = a.compact ? Rect{w - 175, 0, 90, 48} : Rect{w - 238 * s, 0, 116 * s, 48 * s};
    a.body = {0, 48 * s, w, h - 88 * s};
    if (page == Page::home) return a;
    a.chart = a.body;
    if (page == Page::chart) return a;
    a.instruments = a.body;
    if (a.portrait) {
        a.instruments.height = std::round(a.body.height * (page == Page::gauges ? .38f : .26f));
        a.chart.height -= a.instruments.height;
        a.instruments.y = a.chart.bottom();
    } else {
        a.instruments.width = std::round(w * (page == Page::gauges ? .4f : .2f));
        a.chart.width -= a.instruments.width;
        a.instruments.x = a.chart.right();
    }
    return a;
}
} // namespace

Helm::Helm(SDL_Window* window, std::filesystem::path preference)
    : window(window), preference(std::move(preference)) {
    std::string saved;
    if (std::ifstream(this->preference) >> saved) {
        for (int i = 0; i < 3; ++i)
            if (saved == modeNames[i]) model.mode = static_cast<Mode>(i);
    }
    chart::EngineOptions options;
    options.network.offline = true;
    engine = chart::Engine::create(options).value();
    engine->start().value();
    engine->actions().centerOn(model.boat.position).value();
    initial = view();
    initial.metersPerPixel = initialScale;
    reset();
    rebuild();
}

void Helm::select(Mode mode) {
    model.mode = mode;
    model.panel = Panel::none;
    std::ofstream file(preference);
    file << modeNames[static_cast<int>(mode)] << '\n';
    file.close();
    if (!file) std::fprintf(stderr, "Could not save display mode\n");
}

void Helm::show(Page page) {
    model.page = page;
    model.panel = Panel::none;
}

void Helm::open(Panel panel) {
    if (panel == Panel::mob) model.mark = model.boat.position;
    model.panel = panel;
}

void Helm::reset() {
    engine->actions().restore(initial, engine->actions().viewport());
    engine->processEvents();
    ui.invalidate();
}

void Helm::pan(Point delta) {
    engine->actions().panByPixels({delta.x, delta.y});
    engine->processEvents();
    ui.invalidate();
}

void Helm::zoom(double factor, Point anchor) {
    const double current = view().metersPerPixel;
    const double next = std::clamp(current / factor, initialScale / 16, initialScale * 8);
    engine->actions().zoomAt({anchor.x, anchor.y}, current / next);
    engine->processEvents();
    ui.invalidate();
}

bool Helm::shortcut(SDL_Keycode key) {
    if (key == SDLK_ESCAPE || key == SDLK_AC_BACK || key == SDLK_BACKSPACE) {
        if (model.panel == Panel::clearMob)
            open(Panel::mob);
        else if (model.panel != Panel::none)
            open(Panel::none);
        else if (model.page != Page::home)
            show(Page::home);
        else
            return false;
    } else if (key == SDLK_m)
        open(Panel::mob);
    else if (key == SDLK_HOME)
        show(Page::home);
    else if (key == SDLK_d)
        open(model.panel == Panel::modes ? Panel::none : Panel::modes);
    else if (model.panel == Panel::none) {
        if (key == SDLK_1) show(Page::chart);
        if (key == SDLK_2) show(Page::gauges);
        if (key == SDLK_3) show(Page::data);
        if (!area.chart.empty()) {
            switch (key) {
            case SDLK_PLUS:
            case SDLK_KP_PLUS:
            case SDLK_EQUALS: zoom(2, middle(area.chart)); break;
            case SDLK_MINUS:
            case SDLK_KP_MINUS: zoom(.5, middle(area.chart)); break;
            case SDLK_LEFT: pan({48, 0}); break;
            case SDLK_RIGHT: pan({-48, 0}); break;
            case SDLK_UP: pan({0, 48}); break;
            case SDLK_DOWN: pan({0, -48}); break;
            case SDLK_r: reset(); break;
            }
        }
    }
    return true;
}

bool Helm::handle(const SDL_Event& event) {
    if (event.type == SDL_QUIT) return false;
    bool resized = false;
    if (event.type == SDL_WINDOWEVENT) {
        resized = event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED;
        if (event.window.event == SDL_WINDOWEVENT_EXPOSED) ui.invalidate();
    }
    if (event.type == SDL_KEYDOWN) {
        const auto key = event.key.keysym.sym;
        const bool arrow = key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_UP || key == SDLK_DOWN;
        if (event.key.repeat && !arrow) return true;
        // Without focus, Depot offers the key to each widget in insertion order.
        // Only activate the control that the keyboard user can see highlighted.
        const bool activate = key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE;
        if (activate && (!ui.focused() || !ui.focus_visible())) return true;
    }
    const auto before = model;
    if (!input.handle(event) && event.type == SDL_KEYDOWN && !shortcut(event.key.keysym.sym)) return false;

    // Replace the controls only after Depot has finished dispatching the gesture.
    if (resized || before.page != model.page || before.panel != model.panel || before.mode != model.mode)
        rebuild();
    return true;
}

bool Helm::render() {
    if (!ui.update(ReadingClock::now())) return false;
    auto* surface = SDL_GetWindowSurface(window);
    if (!surface) throw std::runtime_error(SDL_GetError());
    if (!frame || frame->w != surface->w || frame->h != surface->h) {
        frame.reset(SDL_CreateRGBSurfaceWithFormat(0, surface->w, surface->h, 32, SDL_PIXELFORMAT_RGBA32));
        if (!frame) throw std::runtime_error(SDL_GetError());
    }
    render_software(
        ui.draw_list(), default_font(),
        {static_cast<Uint8*>(frame->pixels), frame->w, frame->h, static_cast<std::size_t>(frame->pitch)});
    if (SDL_BlitSurface(frame.get(), nullptr, surface, nullptr) || SDL_UpdateWindowSurface(window))
        throw std::runtime_error(SDL_GetError());
    return true;
}

int Helm::timeout() const {
    return sdl2_wait_timeout(ui.next_wakeup(), ReadingClock::now());
}

void Helm::rebuild() {
    ui.pointer_cancel();
    while (!ui.children().empty()) ui.remove(*ui.children().back());
    int width, height;
    SDL_GetWindowSize(window, &width, &height);
    input.fit_window(window, width);
    ui.set_theme(palette(model.mode));
    area = arrange(ui.bounds(), model.page);
    if (model.page == Page::home)
        addHome();
    else {
        const chart::Point size{double(width), double(height)};
        engine->rendering().resize({size, size}).value();
        const auto r = area.chart;
        engine->rendering().setViewport({r.x, r.y, r.width, r.height}).value();
        engine->processEvents();
        addChart();
        if (!area.instruments.empty()) addInstruments();
    }
    if (model.panel != Panel::none) {
        // The page stays visible under the sheet, but Tab cannot go behind it.
        for (const auto& child : ui.children())
            if (auto* button = dynamic_cast<Control*>(child.get())) button->set_enabled(false);
        addPanel();
    }
    addHeader();
}
} // namespace helm
