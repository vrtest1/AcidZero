// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Leo Kuroshita (@kurogedelic)
// Cardputer Zero build: LCD via /dev/fb0 (mmap), keyboard via evdev, sound via SDL2 (PipeWire).
// Pattern follows CardputerZero-Dev/apps/basic/src/fbdev.cpp. Hold Esc ~0.8 s to quit.
#include "acidzero.hpp"
#include "midi_alsa.hpp"
#include <SDL.h>
#include <algorithm>
#include <ctime>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static az::AcidZero* g;
static void audio(void*, Uint8* s, int len) { g->process((int16_t*)s, len / 2); }
static long long nowMs() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000; }

static char codeToChar(int c) {
    static const char d[] = "1234567890", q[] = "qwertyuiop", a[] = "asdfghjkl", z[] = "zxcvbnm";
    if (c >= KEY_1 && c <= KEY_0) return d[c - KEY_1];
    if (c >= KEY_Q && c <= KEY_P) return q[c - KEY_Q];
    if (c >= KEY_A && c <= KEY_L) return a[c - KEY_A];
    if (c >= KEY_Z && c <= KEY_M) return z[c - KEY_Z];
    switch (c) { case KEY_ENTER: return '\n'; case KEY_SPACE: return ' '; case KEY_COMMA: return ','; case KEY_DOT: return '.'; case KEY_MINUS: return '-'; case KEY_EQUAL: return '='; }
    return 0;
}
static bool hasKey(int fd, int code) { unsigned char b[KEY_MAX / 8 + 1] = {}; if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof b), b) < 0) return false; return (b[code / 8] >> (code % 8)) & 1; }
static int openKbd() {
    const char* fixed = "/dev/input/by-path/platform-3f804000.i2c-event";
    int fd = ::open(fixed, O_RDONLY | O_NONBLOCK); if (fd >= 0) return fd;
    for (int i = 0; i < 32; i++) { std::string p = "/dev/input/event" + std::to_string(i); fd = ::open(p.c_str(), O_RDONLY | O_NONBLOCK); if (fd < 0) continue; if (hasKey(fd, KEY_A) && hasKey(fd, KEY_SPACE)) return fd; ::close(fd); }
    return -1;
}
static void pickSpeaker() {  // like basic's Beeper: PipeWire if its socket exists, else the ES8389 ALSA card by name
    const char* dir = getenv("XDG_RUNTIME_DIR");
    if (dir && access((std::string(dir) + "/pipewire-0").c_str(), F_OK) == 0) return;
    FILE* f = fopen("/proc/asound/cards", "r"); if (!f) return; char l[256];
    while (fgets(l, sizeof l, f)) if (strstr(l, "ES8389") || strstr(l, "ardputer")) { int n; if (sscanf(l, " %d", &n) == 1) { setenv("AUDIODEV", ("plughw:" + std::to_string(n) + ",0").c_str(), 0); break; } }
    fclose(f);
}

static std::string settingsPath() { const char* h = getenv("HOME"); std::string d = std::string(h ? h : ".") + "/.config/acidzero"; std::string cmd = "mkdir -p '" + d + "'"; if (system(cmd.c_str())) {} return d + "/settings"; }
static void loadSettings(az::AcidZero& a) {
    FILE* f = fopen(settingsPath().c_str(), "r"); if (!f) return; char l[96];
    while (fgets(l, sizeof l, f)) { int v;
        if (sscanf(l, "midi_on=%d", &v) == 1) a.midi.on = v; else if (sscanf(l, "midi_notes=%d", &v) == 1) a.midi.notes = v; else if (sscanf(l, "midi_channel=%d", &v) == 1) a.midi.channel = std::max(0, std::min(16, v));
        else if (sscanf(l, "volume_db=%d", &v) == 1) a.setVolumeDb(v);
        else for (int i = 0; i < 6; i++) { char k[16]; snprintf(k, sizeof k, "cc%d=%%d", i); if (sscanf(l, k, &v) == 1) a.midi.cc[i] = std::max(0, std::min(127, v)); } }
    fclose(f);
}
static void saveSettings(const az::AcidZero& a) {
    FILE* f = fopen(settingsPath().c_str(), "w"); if (!f) return;
    fprintf(f, "midi_on=%d\nmidi_notes=%d\nmidi_channel=%d\nvolume_db=%d\n", a.midi.on, a.midi.notes, a.midi.channel, a.volumeDb);
    for (int i = 0; i < 6; i++) fprintf(f, "cc%d=%d\n", i, a.midi.cc[i]);
    fclose(f);
}

int main() {
    int fb = ::open("/dev/fb0", O_RDWR); if (fb < 0) { perror("fb0"); return 1; }
    fb_var_screeninfo v; fb_fix_screeninfo x;
    if (ioctl(fb, FBIOGET_VSCREENINFO, &v) < 0 || ioctl(fb, FBIOGET_FSCREENINFO, &x) < 0) { perror("fbinfo"); return 1; }
    size_t size = x.smem_len ? x.smem_len : (size_t)x.line_length * v.yres_virtual;
    uint8_t* mem = (uint8_t*)mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
    if (mem == MAP_FAILED || (v.bits_per_pixel != 16 && v.bits_per_pixel != 32)) { fprintf(stderr, "fb: unsupported\n"); return 1; }
    const int ox = v.xres > az::W ? (v.xres - az::W) / 2 : 0, oy = v.yres > az::H ? (v.yres - az::H) / 2 : 0, bpp = v.bits_per_pixel / 8;
    auto pack = [&](uint32_t c) -> uint32_t {
        auto f = [&](const fb_bitfield& b, uint32_t val) -> uint32_t { return b.length ? (val >> (8 - std::min<unsigned>(b.length, 8))) << b.offset : 0u; };
        return f(v.red, (c >> 16) & 255) | f(v.green, (c >> 8) & 255) | f(v.blue, c & 255); };

    az::AcidZero a; g = &a;
    loadSettings(a);
    if (getenv("ACIDZERO_OPEN_SETTINGS")) a.settings = true;     // test aid: start with the settings screen open
    pickSpeaker(); SDL_Init(SDL_INIT_AUDIO);
    SDL_AudioSpec want{}, have{}; want.freq = az::SR; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 1024; want.callback = audio;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!dev) fprintf(stderr, "audio: %s (running silent)\n", SDL_GetError()); else SDL_PauseAudioDevice(dev, 0);
    az::MidiIn midiIn;       // the audio callback runs on another thread: take the audio lock around every call into the synth
    auto locked = [&](auto fn) { if (dev) SDL_LockAudioDevice(dev); fn(); if (dev) SDL_UnlockAudioDevice(dev); };
    const bool dbg = getenv("ACIDZERO_MIDI_DEBUG") != nullptr;     // test aid: log the MIDI events and the knob they moved
    midiIn.onCC = [&](int ch, int cc, int val) { locked([&] { a.midiCC(ch, cc, val); }); if (dbg) fprintf(stderr, "CC ch%d cc%d=%d -> cutoff %.2f reso %.2f envmod %.2f decay %.2f accent %.2f bpm %d\n", ch + 1, cc, val, a.knob[0], a.knob[1], a.knob[2], a.knob[3], a.knob[4], a.bpm); };
    midiIn.onNote = [&](int ch, int note, int vel) { locked([&] { a.midiNote(ch, note, vel); }); if (dbg) fprintf(stderr, "NOTE ch%d %d vel %d\n", ch + 1, note, vel); };
    midiIn.onStartStop = [&](bool st) { locked([&] { a.midiStartStop(st); }); };
    if (!midiIn.start()) fprintf(stderr, "midi: no ALSA sequencer (MIDI input off)\n");
    if (getenv("ACIDZERO_AUTOPLAY")) { if (dev) SDL_LockAudioDevice(dev); a.togglePlay(); if (dev) SDL_UnlockAudioDevice(dev); }     // test aid: start the sequencer
    int kbd = openKbd(); if (kbd < 0) fprintf(stderr, "keys: no keyboard found\n");

    static uint32_t px[az::W * az::H], shown[az::W * az::H]; memset(shown, 0xFF, sizeof shown);
    bool escDown = false; long long escSince = 0, last = 0;
    for (bool quit = false; !quit;) {
        if (kbd >= 0) {
            pollfd p{kbd, POLLIN, 0}; poll(&p, 1, 15);
            input_event ev[32];
            for (;;) {
                ssize_t n = read(kbd, ev, sizeof ev); if (n <= 0) break;
                for (size_t i = 0; i < (size_t)n / sizeof(input_event); i++) {
                    if (ev[i].type != EV_KEY) continue;
                    if (ev[i].code == KEY_ESC) { if (ev[i].value == 1) { escDown = true; escSince = nowMs(); } else if (ev[i].value == 0) { if (escDown && nowMs() - escSince < 500) { if (dev) SDL_LockAudioDevice(dev); a.key(27, false); if (dev) SDL_UnlockAudioDevice(dev); } escDown = false; } continue; }
                    char c = codeToChar(ev[i].code); if (!c) continue;
                    if (ev[i].value == 0) { if (dev) SDL_LockAudioDevice(dev); a.keyUp(c); if (dev) SDL_UnlockAudioDevice(dev); continue; }
                    if (dev) SDL_LockAudioDevice(dev); a.key(c, ev[i].value == 2); if (dev) SDL_UnlockAudioDevice(dev);
                }
            }
        } else usleep(15000);
        if (a.dirty) { a.dirty = false; saveSettings(a); }
        long long t = nowMs();
        if (escDown && t - escSince >= 800) quit = true;
        if (t - last >= 33) {
            last = t;
            if (dev) SDL_LockAudioDevice(dev); a.render(px); if (dev) SDL_UnlockAudioDevice(dev);
            for (int y = 0; y < az::H; y++) {
                const uint32_t* row = &px[y * az::W]; if (!memcmp(row, &shown[y * az::W], az::W * 4)) continue;
                memcpy(&shown[y * az::W], row, az::W * 4);
                uint8_t* d = mem + (size_t)(v.yoffset + oy + y) * x.line_length + (size_t)(v.xoffset + ox) * bpp;
                if (bpp == 2) { uint16_t* o = (uint16_t*)d; for (int i = 0; i < az::W; i++) o[i] = (uint16_t)pack(row[i]); }
                else { uint32_t* o = (uint32_t*)d; for (int i = 0; i < az::W; i++) o[i] = pack(row[i]); }
            }
        }
    }
    for (int y = 0; y < az::H; y++) memset(mem + (size_t)(v.yoffset + oy + y) * x.line_length + (size_t)(v.xoffset + ox) * bpp, 0, az::W * bpp);
    if (dev) SDL_CloseAudioDevice(dev);
    return 0;
}
