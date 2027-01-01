/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#pragma once
#include <SDL.h>

namespace helm::alarms {
class Audio {
  public:
    ~Audio();
    bool operator()(bool play);

  private:
    SDL_AudioDeviceID device{};
    bool initialized{};
};
}
