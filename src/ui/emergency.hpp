/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#pragma once
#include <SDL.h>

namespace helm {
inline bool emergencyShortcut(const SDL_Event& event) {
    if (event.type != SDL_KEYDOWN) return false;
    const auto key = event.key.keysym;
    if (key.mod & (KMOD_ALT | KMOD_GUI | KMOD_SHIFT)) return false;
    return key.sym == SDLK_PAUSE || (key.sym == SDLK_SPACE && (key.mod & KMOD_CTRL));
}
}
