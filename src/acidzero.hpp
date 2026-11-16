// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Leo Kuroshita (@kurogedelic)
// AcidZero core: Open303 voice (MIT) + 16-step sequencer + 320x170 panel renderer.
// Platform independent: backends feed it keys, pull audio, and blit the pixel buffer.
#pragma once
#include "rosic_Open303.h"
#include "../third_party/font8x8/font8x8_basic.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace az {

constexpr double kDrive = 2.2;   // output drive into the tanh limiter (raise for louder)
constexpr int W = 320, H = 170, SR = 44100, NSTEP = 16;

struct Step { int note = 36; bool rest = false, acc = false, slide = false; };

class AcidZero {
public:
    AcidZero() {
        synth.setSampleRate(SR);
        synth.setVolume(-6);
        applyParams();
        // demo pattern
        const Step demo[NSTEP] = {
            {36,0,0,0},{36,0,0,0},{48,0,1,0},{36,1,0,0},{36,0,0,0},{39,0,0,1},{43,0,1,0},{36,1,0,0},
            {36,0,0,0},{36,0,0,0},{51,0,1,0},{48,0,0,1},{36,0,0,0},{36,1,0,0},{43,0,0,0},{46,0,1,1}};
        for (int i = 0; i < NSTEP; i++) pat[i] = demo[i];
    }

    // ---- audio ----
    void process(int16_t* out, int n) {
        for (int i = 0; i < n; i++) {
            if (holdKnob >= 0 && ++holdTick >= SR / 100) { holdTick = 0; holdStep(0.01); }
            if (playing) tick();
            else if (previewLeft > 0 && --previewLeft == 0 && held >= 0) { synth.noteOn(held, 0, 0); held = -1; }
            double y = synth.getSample();
            y = std::tanh(y * kDrive);                 // soft limiter: peaks stay under full scale, average level goes up
            out[i] = (int16_t)(y * 29000);
        }
    }

    // ---- input: c is lowercase ascii, ' ' or punctuation; repeat = key auto-repeat ----
    void key(char c, bool repeat) {
        if (settings) { settingsKey(c); return; }
        if (c == 'p') { if (!repeat) { settings = true; sel = 0; learning = -1; } return; }
        static const char* noteKeys = "qwertyuioasdfghjkl";   // 18 keys: P is the settings key
        static const char pairs[] = "1234567890";
        // Parameter keys: a press steps once, holding then ramps (see holdStep). Auto-repeat events only keep the hold alive.
        int hk = -1; float hd = 0;
        for (int p = 0; p < 5; p++)
            if (c == pairs[p * 2] || c == pairs[p * 2 + 1]) { hk = p; hd = (c == pairs[p * 2]) ? -1.f : 1.f; }
        if (c == ',' || c == '.') { hk = 5; hd = (c == '.') ? 1.f : -1.f; }
        if (hk >= 0) {
            holdIdle = 0;
            if (!repeat || holdKnob != hk || holdDir != hd) {
                holdKnob = hk; holdDir = hd; holdT = 0; holdTick = 0; bpmF = bpm;
                if (hk < 5) { knob[hk] = clamp01(knob[hk] + hd * 0.02f); applyParams(); }
                else bpm = clampi(bpm + (int)hd, 60, 200), bpmF = bpm;
            }
            return;
        }
        if (repeat) return;  // everything below acts once per press
        const char* q = strchr(noteKeys, c);
        if (q && c) {
            int n = 36 + 12 * octave + (int)(q - noteKeys);
            pat[cursor].note = clampi(n, 24, 96);
            pat[cursor].rest = false;
            preview(pat[cursor].note, pat[cursor].acc);
            return;
        }
        switch (c) {
            case 'z': cursor = (cursor + NSTEP - 1) % NSTEP; break;
            case 'c': cursor = (cursor + 1) % NSTEP; break;
            case 'b': pat[cursor].slide = !pat[cursor].slide; break;
            case 'v': pat[cursor].rest = !pat[cursor].rest; break;
            case 'x': pat[cursor].acc = !pat[cursor].acc; break;
            case 'n': square = !square; applyParams(); break;
            case '-': octave = clampi(octave - 1, -1, 2); break;
            case '=': octave = clampi(octave + 1, -1, 2); break;
            case ' ': togglePlay(); break;
        }
    }

    void keyUp(char c) {
        static const char pairs[] = "1234567890";
        int hk = -1; float hd = 0;
        for (int p = 0; p < 5; p++)
            if (c == pairs[p * 2] || c == pairs[p * 2 + 1]) { hk = p; hd = (c == pairs[p * 2]) ? -1.f : 1.f; }
        if (c == ',' || c == '.') { hk = 5; hd = (c == '.') ? 1.f : -1.f; }
        if (hk == holdKnob && hd == holdDir) holdKnob = -1;
    }

    void togglePlay() {
        if (!playing) {
            playing = true; stepIdx = NSTEP - 1; clock = 1e9; // first tick starts step 0
        } else {
            playing = false;
            if (held >= 0) { synth.noteOn(held, 0, 0); held = -1; }
            synth.allNotesOff();
        }
    }

    // ---- state (read by renderer / tests) ----
    float knob[5] = {0.40f, 0.60f, 0.60f, 0.30f, 0.50f};  // cutoff, reso, envmod, decay, accent
    int bpm = 130, octave = 0, cursor = 0, stepIdx = 0;
    bool playing = false, square = false;
    Step pat[NSTEP];

    // ---- settings (P) and MIDI input ----
    struct MidiCfg { bool on = true, notes = true; int channel = 0; /* 0 = omni */ int cc[6] = {74, 71, 12, 75, 76, 14}; } midi;  // cutoff reso envmod decay accent tempo
    int volumeDb = -6;
    bool settings = false, dirty = false;      // dirty: something changed that the backend should save
    int sel = 0, learning = -1;                // learning: the CC row waiting for a controller to move
    char lastMidi[40] = "-";
    static constexpr int kSettingRows = 11;

    void setVolumeDb(int db) { volumeDb = clampi(db, -30, 0); synth.setVolume(volumeDb); }
    void midiCC(int ch, int cc, int val) {
        snprintf(lastMidi, sizeof lastMidi, "CC%d=%d ch%d", cc, val, ch + 1);
        if (!midi.on || (midi.channel && ch + 1 != midi.channel)) return;
        if (learning >= 0) { midi.cc[learning] = cc; learning = -1; dirty = true; return; }
        for (int i = 0; i < 6; i++) if (cc == midi.cc[i]) {
            if (i < 5) { knob[i] = val / 127.f; applyParams(); }
            else { bpm = clampi(60 + (int)std::lround(val / 127.0 * 140.0), 60, 200); bpmF = bpm; }
        }
    }
    void midiNote(int ch, int note, int vel) {
        snprintf(lastMidi, sizeof lastMidi, "%s %d v%d ch%d", vel ? "NOTE" : "OFF", note, vel, ch + 1);
        if (!midi.on || !midi.notes || (midi.channel && ch + 1 != midi.channel)) return;
        if (vel > 0) { if (!playing) preview(clampi(note, 24, 96), vel > 100); }
        else if (!playing && held == note) { synth.noteOn(held, 0, 0); held = -1; previewLeft = 0; }
    }
    void midiStartStop(bool start) { snprintf(lastMidi, sizeof lastMidi, start ? "START" : "STOP"); if (midi.on && start != playing) togglePlay(); }

    // ---- rendering: 0x00RRGGBB ----
    void render(uint32_t* px) const;

private:
    rosic::Open303 synth;
    double clock = 0;      // samples into the current step
    int held = -1, previewLeft = 0;
    // hold-to-ramp state (knob 0..4, 5 = tempo)
    int holdKnob = -1, holdTick = 0; float holdDir = 0; double holdT = 0, holdIdle = 0, bpmF = 130;
    void holdStep(double dt) {
        holdT += dt; holdIdle += dt;
        if (holdIdle > 1.0) { holdKnob = -1; return; }          // lost key-up: stop by itself
        if (holdT < 0.3) return;                                // short press = single step
        const double rate = 0.25 + std::fmin(holdT - 0.3, 2.0) * 0.4;  // full range per second: 0.25 -> ~1.05
        if (holdKnob < 5) { knob[holdKnob] = clamp01(knob[holdKnob] + (float)(holdDir * rate * dt)); applyParams(); }
        else { bpmF = std::fmin(200.0, std::fmax(60.0, bpmF + holdDir * rate * 140.0 * dt)); bpm = (int)std::lround(bpmF); }
    }

    void settingsKey(char c) {
        const int step = (c == 'c' || c == '=') ? 1 : (c == 'z' || c == '-') ? -1 : 0;
        if (c == 'f') sel = clampi(sel - 1, 0, kSettingRows - 1);
        else if (c == 'x') sel = clampi(sel + 1, 0, kSettingRows - 1);
        else if (c == 'p' || c == 27) { settings = false; learning = -1; dirty = true; }
        else if (step) { learning = -1; adjust(step); }
        else if (c == '\n') {
            if (sel >= 3 && sel <= 8) learning = learning == sel - 3 ? -1 : sel - 3;      // learn: move a knob on the controller
            else if (sel == 10) { static const int d[6] = {74, 71, 12, 75, 76, 14}; for (int i = 0; i < 6; i++) midi.cc[i] = d[i]; dirty = true; }
            else adjust(1);
        }
    }
    void adjust(int d) {
        switch (sel) {
            case 0: midi.on = !midi.on; break;
            case 1: midi.channel = (midi.channel + d + 17) % 17; break;
            case 2: midi.notes = !midi.notes; break;
            case 9: setVolumeDb(volumeDb + d); break;
            default: if (sel >= 3 && sel <= 8) midi.cc[sel - 3] = clampi(midi.cc[sel - 3] + d, 0, 127); break;
        }
        dirty = true;
    }

    static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
    static int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

    double cutoffHz() const { return 300.0 * std::pow(8.0, knob[0]); }
    void applyParams() {
        synth.setCutoff(cutoffHz());
        synth.setResonance(knob[1] * 100.0);
        synth.setEnvMod(knob[2] * 100.0);
        synth.setDecay(200.0 + knob[3] * 1800.0);
        synth.setAccent(knob[4] * 100.0);
        synth.setWaveform(square ? 1.0 : 0.0);
    }
    void preview(int note, bool acc) {
        if (playing) return;
        if (held >= 0) synth.noteOn(held, 0, 0);
        synth.noteOn(note, acc ? 127 : 64, 0);
        held = note; previewLeft = SR / 5;
    }

    void tick() {
        const double len = SR * 60.0 / (bpm * 4.0);
        clock += 1.0;
        if (clock >= len) { clock -= len; if (clock > len) clock = 0; startStep((stepIdx + 1) % NSTEP); }
        else if (held >= 0 && !pat[stepIdx].slide && clock >= len * 0.6) { synth.noteOn(held, 0, 0); held = -1; }
    }
    void startStep(int i) {
        stepIdx = i;
        const Step& s = pat[i];
        const Step& prev = pat[(i + NSTEP - 1) % NSTEP];
        const bool legato = held >= 0 && prev.slide;
        if (s.rest) {
            if (held >= 0) { synth.noteOn(held, 0, 0); held = -1; }
            return;
        }
        if (legato) { synth.noteOn(s.note, s.acc ? 127 : 64, 0); synth.noteOn(held, 0, 0); }
        else { if (held >= 0) synth.noteOn(held, 0, 0); synth.noteOn(s.note, s.acc ? 127 : 64, 0); }
        held = s.note;
    }

    // ---- tiny canvas ----
    struct Canvas {
        uint32_t* p;
        void px(int x, int y, uint32_t c) const { if ((unsigned)x < W && (unsigned)y < H) p[y * W + x] = c; }
        void rect(int x, int y, int w, int h, uint32_t c) const { for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) px(x + i, y + j, c); }
        void frame(int x, int y, int w, int h, uint32_t c) const { rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c); rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c); }
        void line(int x0, int y0, int x1, int y1, uint32_t c) const {
            int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
            for (;;) { px(x0, y0, c); if (x0 == x1 && y0 == y1) break; int e2 = 2 * e; if (e2 >= dy) { e += dy; x0 += sx; } if (e2 <= dx) { e += dx; y0 += sy; } }
        }
        void text(int x, int y, const char* s, uint32_t c) const {
            for (; *s; s++, x += 8) {
                unsigned ch = (unsigned char)*s; if (ch >= 128) continue;
                for (int fy = 0; fy < 8; fy++) for (int fx = 0; fx < 8; fx++) if (font8x8_basic[ch][fy] & (1u << fx)) px(x + fx, y + fy, c);
            }
        }
        void textc(int cx, int y, const char* s, uint32_t c) const { text(cx - (int)strlen(s) * 4, y, s, c); }
    };
    void renderSettings(const Canvas& c) const;
    static uint32_t mix(uint32_t a, uint32_t b, float t) {
        auto ch = [&](int sh) { return (uint32_t)(((a >> sh) & 255) * (1 - t) + ((b >> sh) & 255) * t) & 255; };
        return (ch(16) << 16) | (ch(8) << 8) | ch(0);
    }
};

inline void AcidZero::render(uint32_t* px) const {
    const uint32_t INK = 0x2A2B2D, ORANGE = 0xE0551A, LEDON = 0xFF2E1E, LEDOFF = 0x5A1A14, STRIP = 0x2B2C2E;
    Canvas c{px};
    for (int y = 0; y < H; y++) { uint32_t col = mix(0xE2E4E6, 0xBFC2C5, y < 76 ? y / 76.f : 1.f); c.rect(0, y, W, 1, col); }

    // ---- knob row ----
    static const char* label[6] = {"CUTOFF", "RESO", "ENVMOD", "DECAY", "ACCENT", "TEMPO"};
    for (int i = 0; i < 6; i++) {
        const int cx = 27 + i * 53, cy = 21;
        const float v = i < 5 ? knob[i] : (bpm - 60) / 140.f;
        for (int k = 0; k <= 10; k++) {  // scale ticks
            float a = (-135.f + 27.f * k) * 3.14159265f / 180.f;
            int tx = cx + (int)std::lround(std::sin(a) * 16), ty = cy - (int)std::lround(std::cos(a) * 16);
            c.rect(tx, ty, 2, 2, INK);
        }
        for (int y = -11; y <= 11; y++) for (int x = -11; x <= 11; x++) {  // shaded body
            float d = std::sqrt((float)(x * x + y * y)); if (d > 10.5f) continue;
            float lit = 0.5f + 0.5f * (-(x * 0.5f + y * 0.8f)) / 11.f;
            uint32_t col = d > 9.2f ? 0x55585B : mix(0x8C9094, 0xE6E8EA, lit < 0 ? 0 : lit > 1 ? 1 : lit);
            c.px(cx + x, cy + y, col);
        }
        float a = (-135.f + 270.f * v) * 3.14159265f / 180.f;
        c.line(cx, cy, cx + (int)std::lround(std::sin(a) * 9), cy - (int)std::lround(std::cos(a) * 9), 0x202224);
        c.textc(cx, 40, label[i], INK);
        char b[16];
        switch (i) {
            case 0: snprintf(b, sizeof b, "%d", (int)std::lround(cutoffHz())); break;
            case 3: snprintf(b, sizeof b, "%dms", (int)std::lround(200 + knob[3] * 1800)); break;
            case 5: snprintf(b, sizeof b, "%d", bpm); break;
            default: snprintf(b, sizeof b, "%d", (int)std::lround(knob[i] * 100));
        }
        c.textc(cx, 50, b, ORANGE);
    }

    // ---- title / status row ----
    c.rect(4, 61, 80, 11, INK); c.text(8, 63, "ACIDZERO", ORANGE);
    c.text(92, 63, square ? "WAVE:SQR" : "WAVE:SAW", INK);
    char ob[16]; snprintf(ob, sizeof ob, "OCT%+d", octave); c.text(168, 63, ob, INK);
    c.rect(236, 61, 80, 11, INK);
    c.rect(241, 64, 6, 5, playing ? LEDON : LEDOFF);
    c.text(252, 63, playing ? "RUN " : "STOP", 0xE8E8E8);
    c.text(284, 63, "BPM", 0x9A9A9A);

    // ---- sequencer strip ----
    c.rect(0, 75, W, 95, STRIP);
    c.text(0, 131, "A", ORANGE); c.text(0, 141, "S", ORANGE);
    static const char* nn[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (int i = 0; i < NSTEP; i++) {
        const int x0 = 8 + i * 19; const Step& s = pat[i];
        const bool here = playing && stepIdx == i;
        c.rect(x0 + 5, 79, 6, 3, here ? LEDON : LEDOFF);
        const int ky = 86, kh = 30;
        c.rect(x0, ky, 16, kh, s.rest ? 0x8C8F92 : 0xF2F2F2);
        c.rect(x0, ky + kh - 3, 16, 3, s.rest ? 0x6A6D70 : 0xA4A6A8);
        c.frame(x0, ky, 16, kh, 0x5A5C5E);
        if (s.rest) c.textc(x0 + 8, ky + 11, "-", 0x3A3C3E);
        else {  // one glyph per line (letter / sharp / octave) so nothing touches the key edge
            const char* nm = nn[s.note % 12]; char l[2] = {nm[0], 0}; char o[4]; snprintf(o, sizeof o, "%d", s.note / 12 - 1);
            c.textc(x0 + 8, ky + 2, l, 0x202224);
            if (nm[1]) c.textc(x0 + 8, ky + 10, "#", 0xC03020);
            c.textc(x0 + 8, ky + 18, o, 0x606264);
        }
        if (i == cursor) c.frame(x0 - 1, ky - 1, 18, kh + 2, 0xFFA030);
        char nb[4]; snprintf(nb, sizeof nb, "%d", i + 1);
        c.textc(x0 + 8, 120, nb, i == cursor ? 0xFFFFFF : ORANGE);
        c.rect(x0 + 4, 131, 8, 6, s.acc ? LEDON : LEDOFF);
        c.rect(x0 + 4, 141, 8, 6, s.slide ? 0xFFB02E : 0x4A3A16);
    }
    c.text(8, 153, "Z< C> B:SLIDE V:REST X:ACC N:WAVE", 0x9A9A9A);
    c.text(8, 161, "QWERTY..=NOTE -=:OCT ,.:BPM SPACE", 0x9A9A9A);
    if (settings) renderSettings(c);
}

inline void AcidZero::renderSettings(const Canvas& c) const {
    c.rect(0, 0, W, H, 0x1E1F21);
    c.rect(0, 0, W, 11, 0x2A2B2D); c.text(4, 2, "SETTINGS", 0xE0551A);
    static const char* name[kSettingRows] = {"MIDI IN", "CHANNEL", "NOTES", "CC CUTOFF", "CC RESO", "CC ENVMOD", "CC DECAY", "CC ACCENT", "CC TEMPO", "VOLUME", "RESET CCs"};
    for (int i = 0; i < kSettingRows; i++) {
        const int y = 14 + i * 11; const bool on = i == sel;
        if (on) c.rect(0, y - 1, W, 11, 0x3A3C40);
        c.text(8, y, name[i], on ? 0xFFFFFF : 0xB0B3B6);
        char v[32] = "";
        switch (i) {
            case 0: snprintf(v, sizeof v, "%s", midi.on ? "ON" : "OFF"); break;
            case 1: if (midi.channel) snprintf(v, sizeof v, "%d", midi.channel); else snprintf(v, sizeof v, "OMNI"); break;
            case 2: snprintf(v, sizeof v, "%s", midi.notes ? "ON" : "OFF"); break;
            case 9: snprintf(v, sizeof v, "%d dB", volumeDb); break;
            case 10: snprintf(v, sizeof v, "(Enter)"); break;
            default: if (learning == i - 3) snprintf(v, sizeof v, "move a knob..."); else snprintf(v, sizeof v, "CC %d", midi.cc[i - 3]);
        }
        c.text(120, y, v, learning == i - 3 ? 0xFFB02E : 0xE0551A);
    }
    c.rect(0, 137, W, 1, 0x3A3C40);
    char b[64]; snprintf(b, sizeof b, "last MIDI: %s", lastMidi);
    c.text(8, 141, b, 0xB0B3B6);
    c.text(8, 151, "F X:row   Z C:change   Enter:act", 0x8C8F92);
    c.text(8, 161, "P or Esc: close and save", 0x8C8F92);
}

}  // namespace az
