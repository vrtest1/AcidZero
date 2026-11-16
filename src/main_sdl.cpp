// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Leo Kuroshita (@kurogedelic)
// Desktop build (Mac/Linux): window + keyboard + audio through SDL2. For trying AcidZero without the device.
#include "acidzero.hpp"
#include <SDL.h>
static az::AcidZero* g;
static void audio(void*, Uint8* s, int len) { g->process((int16_t*)s, len / 2); }
static char map(SDL_Keycode k) {
    if (k >= SDLK_a && k <= SDLK_z) return (char)('a' + (k - SDLK_a));
    if (k >= SDLK_0 && k <= SDLK_9) return (char)('0' + (k - SDLK_0));
    switch (k) { case SDLK_SPACE: return ' '; case SDLK_COMMA: return ','; case SDLK_PERIOD: return '.'; case SDLK_MINUS: return '-'; case SDLK_EQUALS: return '='; }
    return 0;
}
int main() {
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO);
    az::AcidZero a; g = &a;
    SDL_Window* w = SDL_CreateWindow("AcidZero", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, az::W * 3, az::H * 3, 0);
    SDL_Renderer* r = SDL_CreateRenderer(w, -1, 0);
    SDL_RenderSetLogicalSize(r, az::W, az::H);
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, az::W, az::H);
    SDL_AudioSpec want{}, have{}; want.freq = az::SR; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 512; want.callback = audio;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    SDL_PauseAudioDevice(dev, 0);
    static uint32_t px[az::W * az::H];
    for (bool quit = false; !quit;) {
        for (SDL_Event e; SDL_PollEvent(&e);) {
            if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) quit = true;
            if (e.type == SDL_KEYUP) { char c = map(e.key.keysym.sym); if (c) { SDL_LockAudioDevice(dev); a.keyUp(c); SDL_UnlockAudioDevice(dev); } }
            if (e.type == SDL_KEYDOWN) { char c = map(e.key.keysym.sym); if (c) { SDL_LockAudioDevice(dev); a.key(c, e.key.repeat); SDL_UnlockAudioDevice(dev); } }
        }
        SDL_LockAudioDevice(dev); a.render(px); SDL_UnlockAudioDevice(dev);
        SDL_UpdateTexture(t, nullptr, px, az::W * 4); SDL_RenderClear(r); SDL_RenderCopy(r, t, nullptr, nullptr); SDL_RenderPresent(r);
        SDL_Delay(16);
    }
    SDL_CloseAudioDevice(dev); SDL_Quit();
}
