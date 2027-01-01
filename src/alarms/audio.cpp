/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "audio.hpp"
#include <array>
#include <cmath>
#include <numbers>

namespace helm::alarms {
Audio::~Audio() {
    if (device) SDL_CloseAudioDevice(device);
    if (initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

bool Audio::operator()(bool play) {
    if (device) SDL_ClearQueuedAudio(device);
    if (!play) return true;
    constexpr int rate = 24000;
    if (device && SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_STOPPED) {
        SDL_CloseAudioDevice(device);
        device = 0;
    }
    if (!device) {
        if (!initialized && SDL_InitSubSystem(SDL_INIT_AUDIO)) return false;
        initialized = true;
        SDL_AudioSpec spec{};
        spec.freq = rate;
        spec.format = AUDIO_S16SYS;
        spec.channels = 1;
        spec.samples = 512;
        device = SDL_OpenAudioDevice(nullptr, 0, &spec, nullptr, 0);
        if (!device) return false;
        SDL_PauseAudioDevice(device, 0);
    }
    std::array<Sint16, rate / 2> samples{};
    for (size_t i = 0; i < samples.size(); ++i) {
        if (i >= 4800 && i < 7200) continue;
        const double hz = i < 4800 ? 880 : 1100;
        samples[i] = Sint16(9000 * std::sin(2 * std::numbers::pi * hz * i / rate));
    }
    return SDL_QueueAudio(device, samples.data(), sizeof samples) == 0;
}
}
