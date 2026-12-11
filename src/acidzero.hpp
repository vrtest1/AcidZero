// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Leo Kuroshita (@kurogedelic)
// AcidZero core: Open303 voice (MIT) + 16-step sequencer + 320x170 panel renderer.
// Platform independent: backends feed it keys, pull audio, and blit the pixel buffer.
#pragma once
#include "rosic_Open303.h"
#include "drums.hpp"
#include "lead.hpp"
#include "assign.hpp"
#include "../third_party/font8x8/font8x8_basic.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <algorithm>
#include <chrono>

namespace az {

constexpr double kDrive = 2.2;   // output drive into the tanh limiter (raise for louder)
constexpr int NPAT = 8, MAXSONG = 32;      // local change: pattern bank A-H and song list
constexpr int W = 320, H = 170, SR = 44100, NSTEP = 16;

struct Step { int note = 36; bool rest = false, acc = false, slide = false; int chord = 0; };

// Harmony for the first lead: a second voice that keeps to the song's key. It takes the first of the two intervals that is in the key.
constexpr int NHARM = 7;
static const char* const kHarmName[NHARM] = {"OFF", "3RD UP", "3RD DOWN", "5TH UP", "6TH UP", "OCT UP", "OCT DOWN"};
static const char* const kHarmSign[NHARM] = {"-", "+3", "-3", "+5", "+6", "+8", "-8"};
static const int kHarm[NHARM][2] = {{0, 0}, {4, 3}, {-3, -4}, {7, 6}, {9, 8}, {12, 12}, {-12, -12}};
static const char* const kNote[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
// Chords for the second lead: semitones above the root. Three notes at most.
constexpr int NCHORD = 8, NTRK = 2;
static const char* const kChordName[NCHORD] = {"OFF", "MAJOR", "MINOR", "7TH", "MINOR 7", "SUS 4", "DIM", "POWER"};
static const char* const kChordSign[NCHORD] = {"-", "M", "m", "7", "m7", "s4", "o", "5"};
static const int kChord[NCHORD][3] = {{0, -1, -1}, {0, 4, 7}, {0, 3, 7}, {0, 4, 10}, {0, 3, 10}, {0, 5, 7}, {0, 3, 6}, {0, 7, 12}};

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
        for (int p = 1; p < NPAT; p++) for (int i = 0; i < NSTEP; i++) bank[p][i].rest = true;
        for (Track& t : trk) for (auto& p : t.step) for (Step& s : p) s = noStep();
        trk[1].wave = 6; trk[1].chord = 1; trk[1].knob[3] = 0.25f; trk[1].knob[4] = 0.50f;
        syn[0].emplace_back(SR); syn[0].emplace_back(SR, false); for (int v = 0; v < 3; v++) syn[1].emplace_back(SR, v == 0);      // the first voice carries the echo
        memset(ccLast, NOCC, sizeof ccLast); defaultBinds();
    }

    // ---- audio ----
    void process(int16_t* out, int n) {            // mono
        int16_t lr[2];
        for (int i = 0; i < n; i++) { processStereo(lr, 1); out[i] = (int16_t)((lr[0] + lr[1]) / 2); }
    }
    void processStereo(int16_t* out, int frames) {
        const bool hp = phones(); drumKit.phones = hp;
        if (scrollDir && (scrollTick += frames) >= SR / 14) { scrollTick = 0; moveSel(scrollDir); }
        double leadGain[NTRK];
        for (int t = 0; t < NTRK; t++) {
            const Track& k = trk[t];
            for (Lead& s : syn[t]) { s.wave = k.wave; s.tone = k.knob[0]; s.length = k.knob[1]; s.vib = k.knob[2]; s.echo = k.knob[3]; s.echoLen = (int)(SR * 60.0 / (bpm * 4.0) * 3); }      // echo: three steps, a dotted eighth
            leadGain[t] = k.knob[4] * k.knob[4] * (hp ? 0.72 : 1.3);
        }
        for (int i = 0; i < frames; i++) {
            if (holdKnob >= 0 && ++holdTick >= SR / 100) { holdTick = 0; holdStep(0.01); }
            for (int t = 0; t < NTRK; t++) if (trk[t].offIn > 0 && --trk[t].offIn == 0 && !playing) leadOff(t);
            if (playing) tick();
            else if (previewLeft > 0 && --previewLeft == 0 && held >= 0) { synth.noteOn(held, 0, 0); held = -1; }
            double y = synth.getSample();
            y = std::tanh(y * kDrive);                 // soft limiter: peaks stay under full scale, average level goes up
            bassGain += ((bassMute ? 0.0 : bassLevel * bassLevel * 1.5625) - bassGain) * 0.002;      // level 80 = as it always was
            float d[2], ld[2] = {0, 0}; drumKit.next(d[0], d[1]);      // local change: drums and leads
            for (int t = 0; t < NTRK; t++) {
                float x = 0, l, r, y = 0; for (Lead& s : syn[t]) { y = s.dry(); x += y; }
                const float side = t ? 0 : (x - 2 * y) * harmWide;       // harmony on headphones: one voice to each side
                if (!t) harmWide += ((hp && chordTo[0] < 1 ? 0.4f : 0.f) - harmWide) * 0.003f;
                chordGain[t] += (chordTo[t] - chordGain[t]) * 0.003f;
                syn[t][0].addEcho(x * chordGain[t], l, r); l += side * chordGain[t]; r -= side * chordGain[t];
                ld[0] += l * (float)leadGain[t]; ld[1] += r * (float)leadGain[t];
            }
            if (!hp) ld[0] = ld[1] = (ld[0] + ld[1]) * 0.5f;
            for (int k = 0; k < 2; k++) {
                // headphones: the bass line a little lower and the whole mix quieter, so the kick has room and nothing is squashed
                double m = (hp ? 0.36 : 0.78) * y * bassGain + d[k] * drumLevel * (hp ? 0.0072 : 0.0115) + ld[k];
                const double am = std::fabs(m);
                if (am > 0.7) m = std::copysign(0.7 + 0.28 * std::tanh((am - 0.7) / 0.28), m);
                out[i * 2 + k] = (int16_t)(m * 32000);
            }
        }
    }

    // ---- input: c is lowercase ascii, ' ' or punctuation; repeat = key auto-repeat ----
    void key(char c, bool repeat) {
        if (settings) { if (!repeat) settingsKey(c); return; }
        if (fileView) { if (fileKey(c, repeat)) return; }
        else if (patView) { if (patKey(c, repeat)) return; }
        else if (c == 27 || c == (drumView ? 'p' : 'r')) { if (!repeat) { patView = pickEdit = true; msg[0] = 0; } return; }
        else if (c == '\t') { if (!repeat) { const int v = ((drumView ? 1 : leadView ? 2 + leadNo : 0) + 1) % 4; drumView = v == 1; leadView = v >= 2; leadNo = v == 3; msg[0] = 0; } return; }      // 303 > drums > lead 1 > lead 2
        else if (drumView) { if (drumKey(c, repeat)) return; }
        else if (leadView && leadKey(c, repeat)) return;
        else if (c == 'i') { if (!repeat) { settings = true; sel = 0; } return; }
        static const char* noteKeys = "awsedftgyhujkolp";     // local change: piano layout, A = C, W = C#, S = D ... P = D#
        static const char pairs[] = "1234567890";
        // Parameter keys: a press steps once, holding then ramps (see holdStep). Auto-repeat events only keep the hold alive.
        int hk = -1; float hd = 0;
        for (int p = 0; p < 5; p++)
            if (c == pairs[p * 2] || c == pairs[p * 2 + 1]) { hk = p; hd = (c == pairs[p * 2]) ? -1.f : 1.f; }
        if (c == ',' || c == '.') { hk = 5; hd = (c == '.') ? 1.f : -1.f; }
        if (hk >= 0) {
            holdIdle = 0;
            if (!repeat || holdKnob != hk || holdDir != hd) {
                holdKnob = hk; holdDir = hd; holdT = 0; holdTrk = patView ? (mixView ? MIX : -1) : leadView ? leadNo : -1; drumF = drumLevel / 100.f; swingF = (swing - 50) / 25.f; holdTick = 0; bpmF = bpm;
                if (hk < 5) turn(hk, hd * 0.02f);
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
            if (advance) cursor = (cursor + 1) % NSTEP;
            return;
        }
        switch (c) {
            case 'z': cursor = (cursor + NSTEP - 1) % NSTEP; break;
            case 'c': cursor = (cursor + 1) % NSTEP; break;
            case 'b': pat[cursor].slide = !pat[cursor].slide; break;
            case 'v': pat[cursor].rest = !pat[cursor].rest; break;
            case 'x': pat[cursor].acc = !pat[cursor].acc; break;
            case 'q': square = !square; applyParams(); break;
            case 'n': case '-': octave = clampi(octave - 1, -1, 2); break;
            case 'm': case '=': octave = clampi(octave + 1, -1, 2); break;
            case '\n': advance = !advance; break;      // local change: move to the next step after each note
            case ' ': togglePlay(); break;
        }
    }

    void keyUp(char c) {
        static const char pairs[] = "1234567890";
        scrollDir = 0;
        int hk = -1; float hd = 0;
        for (int p = 0; p < 5; p++)
            if (c == pairs[p * 2] || c == pairs[p * 2 + 1]) { hk = p; hd = (c == pairs[p * 2]) ? -1.f : 1.f; }
        if (c == ',' || c == '.') { hk = 5; hd = (c == '.') ? 1.f : -1.f; }
        if (hk == holdKnob && hd == holdDir) holdKnob = -1;
    }

    void togglePlay() {
        if (!playing) {
            playing = true; stepIdx = NSTEP - 1; clock = 1e9; // first tick starts step 0
            songPos = -1; if (!songMode) play = edit_;
        } else {
            playing = false;
            if (held >= 0) { synth.noteOn(held, 0, 0); held = -1; }
            synth.allNotesOff(); for (int t = 0; t < NTRK; t++) leadOff(t);
            if (queue >= 0) { const int q = queue; queue = -1; select(q); }
        }
    }

    // ---- state (read by renderer / tests) ----
    float knob[5] = {0.40f, 0.60f, 0.60f, 0.30f, 0.50f};  // cutoff, reso, envmod, decay, accent
    float bassLevel = 0.8f; bool mixView = false;        // mixView: the number keys on the pattern screen set the levels
    int swing = 50;                                      // 50 = straight, 66 = triplets, 75 = the most
    int bpm = 130, octave = 0, cursor = 0, stepIdx = 0;
    bool playing = false, square = false, advance = false;
    // Pattern bank: pat = the pattern on the step screen, play = the one sounding (they differ only in song mode).
    Step bank[NPAT][NSTEP];
    Step* pat = bank[0];
    int edit_ = 0, play = 0, queue = -1;       // queue: pattern that starts at the next bar
    bool pickEdit = true;                      // Enter opens the pattern picked with J / K (else the one at the song cursor)
    bool patView = false, songMode = false, haveClip = false;
    int song[MAXSONG] = {}, songLen = 0, songCur = 0, songPos = -1;
    Step clip[NSTEP];
    // one step of undo for a pattern that was cleared or pasted over
    int patUndo = -1; Step undoBass[NSTEP]; uint8_t undoDrums[8][NSTEP] = {};
    void keepPattern(int p) { patUndo = p; undoPat = -1; std::copy(bank[p], bank[p] + NSTEP, undoBass); for (Track& t : trk) std::copy(t.step[p], t.step[p] + NSTEP, t.undo); memcpy(undoDrums, drums[p], sizeof undoDrums); }
    char msg[40] = "";
    // Drums: one pattern per bank slot. 0 = nothing, 1 = hit, 2 = accented hit.
    uint8_t drums[NPAT][NDRUM][NSTEP] = {}, drumClip[NDRUM][NSTEP] = {}, drumUndo[NDRUM][NSTEP] = {};
    int drumSel = 0, drumLevel = 80, undoPat = -1, beat = -1;
    // The two leads. Steps: rest, acc as for the bass; slide = the step holds the note before it; chord = the kind of harmony (first lead) or chord (second).
    struct Track {
        Step step[NPAT][NSTEP], clip[NSTEP], undo[NSTEP];
        float knob[5] = {0.55f, 0.40f, 0.30f, 0.40f, 0.60f};      // tone, length, vibrato, echo, level
        int wave = 0, oct = 0, chord = 0;                         // chord: the kind of chord (first lead: harmony) the next note gets
        bool mute = false, gate = false; int offIn = 0, note = -1;
    } trk[NTRK];
    static Step noStep() { Step s; s.note = 60; s.rest = true; return s; }
    int key_ = 0;                                                 // the song's key: 0 = C major / A minor, 1 = C# / A#m ...
    bool inKey(int note) const { return 0xAB5 >> ((note - key_ + 120) % 12) & 1; }
    void harmony(int t, int note, int kind, int o[3]) const {     // semitones of each voice from the note, 99 = silent
        o[0] = 0; o[1] = o[2] = 99;
        if (t) { for (int v = 1; v < 3; v++) if (kChord[kind][v] >= 0) o[v] = kChord[kind][v]; }
        else if (kind) o[1] = kHarm[kind][inKey(note + kHarm[kind][0]) ? 0 : 1];
    }
    bool leadView = false; int leadNo = 0;                        // leadNo: the lead on screen, 0 or 1
    bool drumView = false, bassMute = false, drumMute = false, rowMute[NDRUM] = {};
    void select(int p) { edit_ = play = p; pat = bank[p]; }

    // ---- files: this screen only asks (fileReq, fileArg); the backend does the reading and writing, then calls fileDone.
    enum FileOp { F_NONE, F_LIST, F_SAVE, F_LOAD, F_DELETE, F_NEW, F_UNDO, F_MIDI, F_WAV };
    int wavPct = -1;       // how far the WAV file being made has got, -1 = none is
    enum FileMode { FM_LIST, FM_NAME, FM_OVERWRITE, FM_DELETE };
    bool fileView = false; int fileMode = FM_LIST, fileSel = 0; FileOp fileReq = F_NONE;
    std::string fileArg, typed, projName;
    std::vector<std::string> files;
    static bool goodName(const std::string& n) { if (n.empty() || n.size() > 16) return false; for (char c : n) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false; return true; }
    void fileDone(const char* text, const std::vector<std::string>& list) {
        files = list; fileSel = clampi(fileSel, 0, std::max(0, (int)files.size() - 1));
        for (size_t i = 0; i < files.size(); i++) if (files[i] == projName && fileReq != F_DELETE) fileSel = (int)i;
        if (text) snprintf(msg, sizeof msg, "%s", text);
        fileReq = F_NONE;
    }
    void clearProject() {          // everything empty, knobs as they are
        if (playing) togglePlay();
        queue = -1; select(0); undoPat = patUndo = -1; songLen = songCur = 0; songPos = -1; songMode = false; projName.clear(); cursor = 0; key_ = 0; swing = 50;
        for (int p = 0; p < NPAT; p++) for (int i = 0; i < NSTEP; i++) { bank[p][i] = Step(); bank[p][i].rest = true; for (Track& t : trk) t.step[p][i] = noStep(); }
        memset(drums, 0, sizeof drums); bassMute = drumMute = false; for (Track& t : trk) t.mute = false; for (bool& m : rowMute) m = false;
    }

    // ---- saved state (patterns, song, knobs) as text ----
    std::string saveState() const {
        std::string s = "acidzero-patterns 1\n"; char b[96];
        if (!projName.empty()) s += "name " + projName + "\n";
        snprintf(b, sizeof b, "knobs %d %d %d %d %d\n", (int)std::lround(knob[0] * 1000), (int)std::lround(knob[1] * 1000), (int)std::lround(knob[2] * 1000), (int)std::lround(knob[3] * 1000), (int)std::lround(knob[4] * 1000)); s += b;
        snprintf(b, sizeof b, "misc %d %d %d %d\nsong", bpm, square, edit_, songMode); s += b;
        for (int i = 0; i < songLen; i++) { s += ' '; s += (char)('A' + song[i]); }
        s += '\n';
        for (int p = 0; p < NPAT; p++) {
            s += "pat "; s += (char)('A' + p);
            for (int i = 0; i < NSTEP; i++) { const Step& t = bank[p][i]; snprintf(b, sizeof b, " %d:%d", t.note, (t.rest ? 1 : 0) | (t.acc ? 2 : 0) | (t.slide ? 4 : 0)); s += b; }
            s += "\ndrm "; s += (char)('A' + p);
            for (int d = 0; d < NDRUM; d++) { s += ' '; for (int i = 0; i < NSTEP; i++) s += (char)('0' + drums[p][d][i]); }
            s += '\n';
        }
        for (const Track& k : trk) for (int p = 0; p < NPAT; p++) {
            s += &k == trk ? "led " : "ld2 "; s += (char)('A' + p);
            for (int i = 0; i < NSTEP; i++) { const Step& t = k.step[p][i]; snprintf(b, sizeof b, " %d:%d", t.note, (t.rest ? 1 : 0) | (t.acc ? 2 : 0) | (t.slide ? 4 : 0) | t.chord << 3); s += b; }
            s += '\n';
        }
        for (const Track& t : trk) {
            snprintf(b, sizeof b, "%s %d %d", &t == trk ? "lead" : "syn2", t.wave, t.oct); s += b;
            for (float k : t.knob) { snprintf(b, sizeof b, " %d", (int)std::lround(k * 1000)); s += b; }
            s += '\n';
        }
        snprintf(b, sizeof b, "chord %d\nharm %d\nkey %d\n", trk[1].chord, trk[0].chord, key_); s += b;
        snprintf(b, sizeof b, "drumlevel %d\nbasslevel %d\nswing %d\n", drumLevel, (int)std::lround(bassLevel * 100), swing); s += b;
        return s;
    }
    void loadLine(const char* l) {
        int v[7];
        char nm[20];
        if (sscanf(l, "name %18s", nm) == 1) { if (goodName(nm)) projName = nm; }
        else if (sscanf(l, "lead %d %d %d %d %d %d %d", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6) == 7 || sscanf(l, "syn2 %d %d %d %d %d %d %d", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6) == 7) {
            Track& t = trk[l[0] == 's']; t.wave = clampi(v[0], 0, NLEAD - 1); t.oct = clampi(v[1], -2, 2); for (int i = 0; i < 5; i++) t.knob[i] = clamp01(v[i + 2] / 1000.f); }
        else if (sscanf(l, "chord %d", v) == 1) trk[1].chord = clampi(v[0], 0, NCHORD - 1);
        else if (sscanf(l, "harm %d", v) == 1) trk[0].chord = clampi(v[0], 0, NHARM - 1);
        else if (sscanf(l, "key %d", v) == 1) key_ = clampi(v[0], 0, 11);
        else if (sscanf(l, "knobs %d %d %d %d %d", v, v + 1, v + 2, v + 3, v + 4) == 5) { for (int i = 0; i < 5; i++) knob[i] = clamp01(v[i] / 1000.f); applyParams(); }
        else if (sscanf(l, "misc %d %d %d %d", v, v + 1, v + 2, v + 3) == 4) { bpm = clampi(v[0], 60, 200); bpmF = bpm; square = v[1] != 0; songMode = v[3] != 0; select(clampi(v[2], 0, NPAT - 1)); applyParams(); }
        else if (!strncmp(l, "song", 4)) { songLen = 0; for (l += 4; *l; l++) if (*l >= 'A' && *l < 'A' + NPAT && songLen < MAXSONG) song[songLen++] = *l - 'A'; songCur = songLen ? songLen - 1 : 0; }
        else if (sscanf(l, "drumlevel %d", v) == 1) drumLevel = clampi(v[0], 0, 100);
        else if (sscanf(l, "swing %d", v) == 1) swing = clampi(v[0], 50, 75);
        else if (sscanf(l, "basslevel %d", v) == 1) bassLevel = clampi(v[0], 0, 100) / 100.f;
        else if (!strncmp(l, "drm ", 4) && l[4] >= 'A' && l[4] < 'A' + NPAT) {
            auto& t = drums[l[4] - 'A']; int k = 0;
            for (l += 5; *l && k < NDRUM * NSTEP; l++) if (*l >= '0' && *l <= '2') { t[k / NSTEP][k % NSTEP] = *l - '0'; k++; }
        }
        else if ((!strncmp(l, "pat ", 4) || !strncmp(l, "led ", 4) || !strncmp(l, "ld2 ", 4)) && l[4] >= 'A' && l[4] < 'A' + NPAT) {
            const bool bass = l[0] == 'p', two = l[2] == '2'; Step* t = (bass ? bank : trk[two].step)[l[4] - 'A']; l += 5; int note, fl, n;
            for (int i = 0; i < NSTEP && sscanf(l, " %d:%d%n", &note, &fl, &n) == 2; i++, l += n) { t[i].note = clampi(note, 24, bass ? 96 : 108); t[i].rest = fl & 1; t[i].acc = fl & 2; t[i].slide = fl & 4; t[i].chord = bass ? 0 : std::min(fl >> 3 & 7, (two ? NCHORD : NHARM) - 1); }
        }
    }

    // ---- settings (P) and MIDI input ----
    struct MidiCfg { bool on = true, notes = true; int channel = 0; /* 0 = omni */ } midi;
    int volumeDb = -6;
    bool settings = false, dirty = false;      // dirty: something changed that the backend should save
    int sel = 0;
    char lastMidi[40] = "-";
    static constexpr int kSettingRows = 6;
    int output = 0; bool jack = false;         // local change: output 0 = auto, 1 = speaker, 2 = headphones; jack = something is plugged in
    bool phones() const { return output == 2 || (output == 0 && jack); }

    void setVolumeDb(int db) { volumeDb = clampi(db, -30, 0); synth.setVolume(volumeDb); }
    void midiCC(int ch, int cc, int val) {
        snprintf(lastMidi, sizeof lastMidi, "CC%d=%d ch%d", cc, val, ch + 1);
        if (ch < 0 || ch > 15 || cc < 0 || cc > 127) return;
        val = clampi(val, 0, 127);
        const int before = ccLast[mpd][ch][cc]; ccLast[mpd][ch][cc] = (uint8_t)val;
        if (!midi.on) return;
        if (assignView) { touch(false, ch, cc, val); return; }
        const Bind* b = bindFor(false, ch, cc); if (!b) return;
        const Fn& f = functions()[b->fn];
        if (f.kind == FK_PARAM) setParam(f.arg, val / 127.f);
        else if (f.kind == FK_SCREENKNOB) { if (before != NOCC) nudge(screenParam(f.arg), before, val); }
        else if ((val >= 64) != (before != NOCC && before >= 64)) trigger(f, val >= 64, val);       // a button that sends a controller
    }
    void midiNote(int ch, int note, int vel) {
        snprintf(lastMidi, sizeof lastMidi, "%s %d v%d ch%d", vel ? "NOTE" : "OFF", note, vel, ch + 1);
        if (!midi.on) return;
        if (assignView && vel > 0) { touch(true, ch, note, vel); return; }
        note = padBank(ch, note, vel > 0);
        if (const Bind* b = bindFor(true, ch, note)) { trigger(functions()[b->fn], vel > 0, vel); return; }
        if (!midi.notes || (midi.channel && ch + 1 != midi.channel)) return;
        playNote(note, vel);
    }
    // On the pattern screen the MPD218's banks A and C change places: A picks patterns, C plays. A pad is let go as what it was pressed as.
    uint8_t padSwapped[128] = {};
    int padBank(int ch, int note, bool on) {
        if (!mpd || ch != 9 || !((note >= 36 && note < 52) || (note >= 68 && note < 84))) return note;
        if (on) padSwapped[note] = patView && !fileView && !settings;
        return padSwapped[note] ? (note < 52 ? note + 32 : note - 32) : note;
    }
    void playNote(int note, int vel) {
        if (leadView) { Track& t = trk[leadNo]; if (vel > 0) { leadOn(leadNo, clampi(note, 24, 108), t.chord, vel > 100); t.offIn = 0; t.gate = false; t.note = note; } else if (note == t.note) leadOff(leadNo); return; }
        if (vel > 0) { if (!playing) preview(clampi(note, 24, 96), vel > 100); }
        else if (!playing && held == note) { synth.noteOn(held, 0, 0); held = -1; previewLeft = 0; }
    }

    // ---- assignments: which function each MIDI pad or knob works ----
    static constexpr uint8_t NOCC = 255;
    std::vector<Bind> binds[2], bindsBefore[2]; // [1] = for the MPD218 only, [0] = for everything else; bindsBefore: what U on the assign screen goes back to
    bool mpd = false, mpdHere = false;          // set by the backend: the message being handed over comes from an MPD218; one is plugged in
    bool touchMpd = false; int mapsVer = 0;     // the control last touched is on an MPD218; version of the settings file being read
    bool shownSet() const { return touched ? touchMpd : mpdHere; }
    bool assignView = false, touched = false, touchNote = false;      // the control last touched on the assign screen
    int touchCh = 0, touchNum = 0, touchVal = 0, fnSel = 0;
    char assignMsg[40] = "";
    bool listed(int f) const { return !(touched && touchNote && functions()[f].group == G_KNOB); }       // a pad cannot be a knob
    std::vector<std::pair<char, bool>> midiKeys;       // keys pressed (true) or let go by MIDI: the backend calls pump() from its key thread
    void pump() { std::vector<std::pair<char, bool>> k; k.swap(midiKeys); for (auto& e : k) if (e.second) key(e.first, false); else keyUp(e.first); }

    const Bind* bindFor(bool note, int ch, int num, int m = -1) const {      // m: which set, -1 = the one for the device now talking
             // an assignment to this very channel comes before one to any channel
        const Bind* any = nullptr;
        for (const Bind& b : binds[m < 0 ? mpd : m]) if (b.note == note && b.num == num) { if (b.ch == ch) return &b; if (b.ch < 0) any = &b; }
        return any && (!midi.channel || ch + 1 == midi.channel) ? any : nullptr;
    }
    void unbind(bool note, int ch, int num, int m = -1) { auto& set = binds[m < 0 ? mpd : m]; set.erase(std::remove_if(set.begin(), set.end(), [&](const Bind& b) { return b.note == note && b.num == num && (b.ch < 0 || ch < 0 || b.ch == ch); }), set.end()); }
    void bind(bool note, int ch, int num, int fn, int m = -1) { if (fn < 0 || (note && functions()[fn].group == G_KNOB)) return; unbind(note, ch, num, m); binds[m < 0 ? mpd : m].push_back({note, ch, num, fn}); }
    void defaultBinds() {
        static const char* id[6] = {"cutoff", "reso", "envmod", "decay", "accent", "tempo"}; static const int cc[6] = {74, 71, 12, 75, 76, 14};
        binds[0].clear(); for (int i = 0; i < 6; i++) bind(false, -1, cc[i], functionById(id[i]), 0);
        mpd218();
    }
    void mpd218() {      // only the MPD218 gets these
        binds[1].clear();
             // Akai MPD218 as it leaves the factory: pads = notes 36-83 on channel 10 in three banks
        static const char* a[16] = {"pata", "patb", "patc", "patd", "pate", "patf", "patg", "path", "play", "tap", "screen-patterns", "key-tab", "mute1", "mute2", "mute3", "mute4"};
        for (int i = 0; i < 16; i++) {
            bind(true, 9, 36 + i, functionById(i < 8 ? "spad" + std::to_string(i + 1) : a[i]), 1);      // pads 9-16 do the same on every screen
            bind(true, 9, 68 + i, functionById(a[i]), 1);
            bind(true, 9, 52 + i, functionById("step" + std::to_string((3 - i / 4) * 4 + i % 4 + 1)), 1);       // step 1 = top left
        }
        static const int cc[6] = {3, 9, 12, 13, 14, 15};
        static const char* k[6] = {"basslevel", "drumlevel", "lead1level", "lead2level", "swing", "tempo"};
        for (int i = 0; i < 6; i++) { bind(false, -1, cc[i], functionById("sknob" + std::to_string(i + 1)), 1); bind(false, -1, 16 + i, functionById(k[i]), 1); }
    }
    std::string saveBinds() const {
        std::string s = "maps=3\n";
        for (int m = 0; m < 2; m++) for (const Bind& b : binds[m]) s += std::string(m ? "mpd=" : "map=") + (b.note ? "note " : "cc ") + std::to_string(b.ch + 1) + " " + std::to_string(b.num) + " " + functions()[b.fn].id + "\n";
        return s;
    }
    bool loadBind(const char* l) {      // a line of the settings file; channel 0 = any
        char kind[8], id[24]; int ch, num;
        if (!strncmp(l, "maps=", 5)) {      // 1 (local18) and 2 (local19): one list for every device, so it was the MPD218's
            mapsVer = l[5] - '0';
            if (mapsVer >= 2) binds[1].clear();
            if (mapsVer >= 3) binds[0].clear();
            return true;
        }
        const bool forMpd = !strncmp(l, "mpd=", 4) || mapsVer < 3;
        if ((!strncmp(l, "map=", 4) || !strncmp(l, "mpd=", 4)) && sscanf(l + 4, "%7s %d %d %23s", kind, &ch, &num, id) == 4) {
            if (mapsVer < 2 && !ch && ((num == 12 && !strcmp(id, "envmod")) || (num == 14 && !strcmp(id, "tempo")))) return true;      // the old defaults for two of the MPD218's knobs
            if (ch >= 0 && ch <= 16 && num >= 0 && num <= 127) bind(!strcmp(kind, "note"), ch - 1, num, functionById(id), forMpd); return true; }
        if (sscanf(l, "cc%d=%d", &ch, &num) == 2) {      // up to 0.2.0+local17: six knobs and nothing else
            static const char* old[6] = {"cutoff", "reso", "envmod", "decay", "accent", "tempo"};
            if (ch < 0 || ch > 5 || num < 0 || num > 127) return true;
            static const int was[6] = {74, 71, 12, 75, 76, 14}; if (num == was[ch]) return true;      // never changed: today's defaults
            const int f = functionById(old[ch]); auto& set = binds[0]; set.erase(std::remove_if(set.begin(), set.end(), [&](const Bind& b) { return b.fn == f; }), set.end());
            bind(false, -1, num, f, 0); return true;
        }
        return false;
    }
    void midiStartStop(bool start) { snprintf(lastMidi, sizeof lastMidi, start ? "START" : "STOP"); if (midi.on && start != playing) togglePlay(); }

    // ---- rendering: 0x00RRGGBB ----
    void render(uint32_t* px) const;
    int sysVol = -1;               // system volume in percent, filled in by the backend (-1 = unknown)
    void renderVolume(uint32_t* px) const {       // over whatever is on screen
        if (sysVol < 0) return;
        Canvas c{px}; char b[16]; snprintf(b, sizeof b, "VOL %d%%", sysVol);
        c.rect(90, 70, 140, 30, 0x101113); c.frame(90, 70, 140, 30, 0xFFB02E);
        c.textc(160, 75, b, 0xFFFFFF);
        c.rect(100, 88, 120, 6, 0x36383B); c.rect(100, 88, std::min(120, sysVol * 120 / 100), 6, 0xFFB02E);
    }

private:
    rosic::Open303 synth;
    Drums drumKit{(double)SR};
    double bassGain = 1;
    std::vector<Lead> syn[NTRK];       // two voices for the first lead (melody, harmony), three for the second
    float harmWide = 0;
    float chordGain[NTRK] = {1, 1}, chordTo[NTRK] = {1, 1};
    static constexpr int MIX = -2;
    uint8_t ccLast[2][16][128];        // the last value of every controller (the MPD218 apart)
    int scrollDir = 0, scrollTick = 0; // assign screen: F or X held down
    int shadowP = -1; float shadowV = 0;
    double tapLast = 0, tapGap = 0;

    // ---- what the assigned pads and knobs do ----
    static int whole(int p, float v) { return (int)std::lround(p == P_DRUMLEVEL ? v * 100 : p == P_TEMPO ? 60 + v * 140 : 50 + v * 25); }
    float getParam(int p) const {
        switch (p) { case P_BASSLEVEL: return bassLevel; case P_DRUMLEVEL: return drumLevel / 100.f; case P_TEMPO: return (bpm - 60) / 140.f; case P_SWING: return (swing - 50) / 25.f; }
        return p < P_BASSLEVEL ? knob[p] : trk[(p - P_LEAD1) / 5].knob[(p - P_LEAD1) % 5];
    }
    void setParam(int p, float v) {
        v = clamp01(v);
        switch (p) {
            case P_BASSLEVEL: bassLevel = v; return;
            case P_DRUMLEVEL: drumLevel = whole(p, v); drumF = v; return;
            case P_TEMPO: bpm = whole(p, v); bpmF = bpm; return;
            case P_SWING: swing = whole(p, v); swingF = v; return;
        }
        if (p < P_BASSLEVEL) { knob[p] = v; applyParams(); } else trk[(p - P_LEAD1) / 5].knob[(p - P_LEAD1) % 5] = v;
    }
    int screenParam(int k) const {      // the parameter that knob k (0-5) of the screen stands for
        if (k == 5) return P_TEMPO;
        if (patView && mixView) { static const int m[5] = {P_BASSLEVEL, P_DRUMLEVEL, P_LEAD1 + 4, P_LEAD2 + 4, P_SWING}; return m[k]; }
        return leadView && !patView ? (leadNo ? P_LEAD2 : P_LEAD1) + k : k;
    }
    // A knob that changes jobs with the screen must not make the sound jump: move by the same share of the way left.
    void nudge(int p, int from, int to) {
        if (from == to) return;
        float v = getParam(p);
        if (p >= P_DRUMLEVEL && p <= P_SWING && shadowP == p && whole(p, shadowV) == whole(p, v)) v = shadowV;      // these are kept as whole numbers: small moves add up here
        v = to > from ? v + (1 - v) * (to - from) / (127 - from) : v - v * (from - to) / from;
        shadowP = p; shadowV = v; setParam(p, v);
    }
    // Pad i (0-15) does what suits the screen: the note keys from the left, or the drums (twice over); on the pattern screen, as on the screen before it. It never changes the steps.
    struct PadNote { int trk = -2, note = 0; } padNote[16];      // what each pad is holding: trk -1 = the 303, -2 = nothing
    void screenPad(int i, bool on, int vel) {
        PadNote& h = padNote[i];
        if (h.trk >= 0) { if (trk[h.trk].note == h.note) leadOff(h.trk); }
        else if (h.trk == -1 && !playing && held == h.note) { synth.noteOn(held, 0, 0); held = -1; previewLeft = 0; }
        h.trk = -2;
        if (!on || fileView) return;
        if (drumView) { trigger(Fn{"", "", 0, FK_DRUM, i % 8}, true, vel); return; }
        h.trk = leadView ? leadNo : -1;
        h.note = leadView ? clampi(60 + 12 * trk[leadNo].oct + i, 24, 108) : clampi(36 + 12 * octave + i, 24, 96);
        playNote(h.note, vel);
    }
    void trigger(const Fn& f, bool on, int vel) {
        if (f.kind == FK_KEY) { if (midiKeys.size() < 64) midiKeys.push_back({(char)f.arg, on}); return; }
        if (f.kind == FK_SCREENPAD) { screenPad(f.arg, on, vel); return; }
        if (!on) return;
        const bool busy = settings || fileView;       // don't pull a menu away
        switch (f.kind) {
            case FK_DRUM: drumKit.hit(f.arg, 0.35f + 0.65f * vel / 127.f); if (drumView && !patView) drumSel = f.arg; break;
            case FK_PLAY: togglePlay(); break;
            case FK_TAP: {
                const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(), gap = now - tapLast;
                if (gap < 0.2) break;                                                   // one hit counted twice
                tapLast = now;
                if (gap > 1.5) { tapGap = 0; break; }                                   // the first tap
                tapGap = tapGap > 0 && std::fabs(gap / tapGap - 1) < 0.3 ? tapGap * 0.6 + gap * 0.4 : gap;
                bpm = clampi((int)std::lround(60 / tapGap), 60, 200); bpmF = bpm; break; }
            case FK_BPM: bpm = clampi(bpm + f.arg, 60, 200); bpmF = bpm; break;
            case FK_SOUND: if (!f.arg) { square = !square; applyParams(); } else { Track& t = trk[f.arg - 1]; t.wave = (t.wave + 1) % NLEAD; } break;
            case FK_PATTERN:
                if (songMode) { edit_ = f.arg; pat = bank[edit_]; pickEdit = true; if (!playing) play = edit_; }       // a song chooses what plays: this one is to edit
                else if (!playing) select(f.arg);
                else queue = f.arg == play ? -1 : f.arg;
                break;
            case FK_MUTE:
                if (f.arg == 0) bassMute = !bassMute;
                else if (f.arg == 1) drumMute = !drumMute;
                else { Track& t = trk[f.arg - 2]; t.mute = !t.mute; if (t.mute) leadOff(f.arg - 2); }
                break;
            case FK_DRUMMUTE: rowMute[f.arg] = !rowMute[f.arg]; break;
            case FK_SCREEN: {
                if (busy) break;
                msg[0] = 0;
                if (f.arg == 5) { mixView = !patView || !mixView; patView = pickEdit = true; break; }      // the levels on the pattern screen, on or off
                if (f.arg == 4) { patView = !patView; pickEdit = true; break; }      // again = back
                const int v = f.arg >= 0 ? f.arg : ((drumView ? 1 : leadView ? 2 + leadNo : 0) + (patView ? 0 : 1)) % 4;      // from the pattern screen, NEXT goes back to the one before
                patView = false; drumView = v == 1; leadView = v >= 2; leadNo = v == 3; break; }
            case FK_STEP:
                if (busy || patView) break;
                if (!drumView) { cursor = f.arg; break; }
                memcpy(drumUndo, drums[edit_], sizeof drumUndo); undoPat = edit_;
                { uint8_t& s = drums[edit_][drumSel][f.arg]; s = s ? 0 : vel > 100 ? 2 : 1; if (s && !playing) drumKit.hit(drumSel, s == 2 ? 1.0f : 0.7f); }
                break;
        }
    }

    // ---- assign screen ----
    void touch(bool note, int ch, int num, int val) {
        const bool same = touched && touchNote == note && touchCh == ch && touchNum == num && touchMpd == mpd;
        touched = true; touchNote = note; touchCh = ch; touchNum = num; touchVal = val; touchMpd = mpd;
        if (same) return;
        assignMsg[0] = 0;
        if (const Bind* b = bindFor(note, ch, num)) fnSel = b->fn;
        else if (!listed(fnSel)) { fnSel = 0; while (!listed(fnSel)) fnSel++; }
    }
    void moveSel(int d) { const int n = (int)functions().size(), f = fnSel + d; if (f >= 0 && f < n && listed(f)) fnSel = f; }
    void moveGroup(int d) {
        const auto& f = functions(); int i = fnSel; const int n = (int)f.size(), g = f[i].group;
        if (d > 0) { while (i < n && f[i].group == g) i++; if (i == n) i = 0; while (!listed(i)) i++; }
        else {
            while (i > 0 && f[i - 1].group == g) i--;
            i = i > 0 && listed(i - 1) ? i - 1 : n - 1;
            const int to = f[i].group; while (i > 0 && f[i - 1].group == to) i--;
        }
        fnSel = i;
    }
    void assignKey(char c) {
        auto keep = [&] { for (int m = 0; m < 2; m++) bindsBefore[m] = binds[m]; dirty = true; };
        switch (c) {
            case 'f': case 'x': scrollDir = c == 'x' ? 1 : -1; scrollTick = -SR / 3; moveSel(scrollDir); break;
            case 'c': case 'z': moveGroup(c == 'c' ? 1 : -1); break;
            case '\n':
                if (!touched) { snprintf(assignMsg, sizeof assignMsg, "FIRST HIT A PAD OR TURN A KNOB"); break; }
                if (!listed(fnSel)) break;
                keep(); bind(touchNote, touchCh, touchNum, fnSel, touchMpd); snprintf(assignMsg, sizeof assignMsg, "OK: %s", functions()[fnSel].name.c_str()); break;
            case 8:
                if (!touched) { snprintf(assignMsg, sizeof assignMsg, "FIRST HIT A PAD OR TURN A KNOB"); break; }
                keep(); unbind(touchNote, touchCh, touchNum, touchMpd); snprintf(assignMsg, sizeof assignMsg, "CLEARED  (U: UNDO)"); break;
            case 'm': keep(); mpd218(); snprintf(assignMsg, sizeof assignMsg, "MPD218 READY  (U: UNDO)"); break;
            case 'u':
                if (bindsBefore[0].empty() && bindsBefore[1].empty()) { snprintf(assignMsg, sizeof assignMsg, "NOTHING TO UNDO"); break; }
                for (int m = 0; m < 2; m++) binds[m].swap(bindsBefore[m]); dirty = true; snprintf(assignMsg, sizeof assignMsg, "UNDO"); break;
            case 'i': case 'p': case '\t': case 27: assignView = false; scrollDir = 0; break;
        }
    }
    int holdTrk = -1; float drumF = 0.8f, swingF = 0;      // whose knob is being held: -1 = the 303's, MIX = the mixer's
    void turn(int k, float by) {
        if (holdTrk == MIX) {
            float* lv[4] = {&bassLevel, &drumF, &trk[0].knob[4], &trk[1].knob[4]};
            if (k < 4) *lv[k] = clamp01(*lv[k] + by);
            if (k == 4) { swingF = clamp01(swingF + by * 2); swing = 50 + (int)std::lround(swingF * 25); if (songMode) snprintf(msg, sizeof msg, "SWING %d%%", swing); }
            if (k == 1) drumLevel = (int)std::lround(drumF * 100);
            return;
        }
        float& kn = (holdTrk >= 0 ? trk[holdTrk].knob : knob)[k]; kn = clamp01(kn + by); applyParams();
    }
    void leadOn(int t, int note, int chord, bool acc) {
        int o[3]; harmony(t, note, chord, o);
        for (size_t v = 0; v < syn[t].size(); v++) if (o[v] != 99) syn[t][v].on(note + o[v], acc); else syn[t][v].off();
        chordTo[t] = o[1] == 99 ? 1.f : t ? 0.55f : 0.72f;
    }
    void leadOff(int t) { for (Lead& s : syn[t]) s.off(); }
    bool nextLeadHolds(int t) const {        // does the coming step hold the lead's note?
        const auto& lead = trk[t].step;
        if (stepIdx < NSTEP - 1) return lead[play][stepIdx + 1].slide;
        const int p = songMode ? (songLen ? song[(songPos + 1) % songLen] : play) : queue >= 0 ? queue : play;
        return lead[p][0].slide;
    }
    double clock = 0;      // samples into the current step
    int held = -1, previewLeft = 0;
    // hold-to-ramp state (knob 0..4, 5 = tempo)
    int holdKnob = -1, holdTick = 0; float holdDir = 0; double holdT = 0, holdIdle = 0, bpmF = 130;
    void holdStep(double dt) {
        holdT += dt; holdIdle += dt;
        if (holdIdle > 5.0) { holdKnob = -1; return; }          // lost key-up: stop by itself (local change: 1 -> 5 s, this keyboard sends no auto-repeat)
        if (holdT < 0.3) return;                                // short press = single step
        const double rate = 0.25 + std::fmin(holdT - 0.3, 2.0) * 0.4;  // full range per second: 0.25 -> ~1.05
        if (holdKnob < 5) turn(holdKnob, (float)(holdDir * rate * dt));
        else { bpmF = std::fmin(200.0, std::fmax(60.0, bpmF + holdDir * rate * 140.0 * dt)); bpm = (int)std::lround(bpmF); }
    }

    // Pattern screen. Returns true if the key was used; knob, tempo, waveform and play keys fall through.
    bool patKey(char c, bool repeat) {
        if ((c >= '0' && c <= '9') || c == ',' || c == '.') return false;
        if (repeat) return true;
        if (c == ' ' || c == 'q') return false;
        msg[0] = 0;
        if (c == 'r' || c == 'p' || c == 27) { patView = false; return true; }
        if (c == 's') { fileView = true; fileMode = FM_LIST; fileReq = F_LIST; return true; }
        if (c == 'n' || c == 'm' || c == 'l' || c == 'o') { muteKey(c); return true; }
        if (c == 'w') { mixView = !mixView; return true; }
        if (c == 'i' || c == 'u') {
            key_ = (key_ + (c == 'i' ? 1 : 11)) % 12;
            snprintf(msg, sizeof msg, "KEY %s MAJOR / %s MINOR", kNote[key_], kNote[(key_ + 9) % 12]);
            return true;
        }
        if (c == '\t') {
            songMode = !songMode; songPos = -1; queue = -1;
            if (!songMode) select(play);
            return true;
        }
        if (c == '\n') { if (songMode && songLen && !pickEdit) { edit_ = song[songCur]; pat = bank[edit_]; if (!playing) play = edit_; } patView = false; return true; }
        if (c >= 'a' && c < 'a' + NPAT) {
            const int p = c - 'a';
            if (songMode) {
                if (songLen >= MAXSONG) { snprintf(msg, sizeof msg, "SONG IS FULL"); return true; }
                const int at = songLen ? songCur + 1 : 0;
                for (int i = songLen; i > at; i--) song[i] = song[i - 1];
                song[at] = p; songLen++; songCur = at; pickEdit = false;
                if (at <= songPos) songPos++;
            }
            else if (!playing) select(p);
            else queue = (p == play) ? -1 : p;
            return true;
        }
        if (songMode) {
            if (c == 'z' || c == 'x' || c == 8) pickEdit = false;
            if (c == 'j' || c == 'k') { pickEdit = true; edit_ = (edit_ + (c == 'k' ? 1 : NPAT - 1)) % NPAT; pat = bank[edit_]; }      // which pattern R opens
            else if (c == 'z' && songLen) songCur = (songCur + songLen - 1) % songLen;
            else if (c == 'x' && songLen) songCur = (songCur + 1) % songLen;
            else if (c == 8 && songLen) {
                for (int i = songCur; i < songLen - 1; i++) song[i] = song[i + 1];
                songLen--;
                if (songCur <= songPos) songPos--;
                if (songCur > 0) songCur--;
            }
        }
        else if (c == 'x') { for (int i = 0; i < NSTEP; i++) clip[i] = pat[i]; memcpy(drumClip, drums[edit_], sizeof drumClip); for (Track& t : trk) std::copy(t.step[edit_], t.step[edit_] + NSTEP, t.clip); haveClip = true; snprintf(msg, sizeof msg, "COPIED %c", 'A' + edit_); }
        else if (c == 'v') {
            const int to = queue >= 0 ? queue : edit_;
            if (!haveClip) snprintf(msg, sizeof msg, "NOTHING COPIED YET");
            else { keepPattern(to); for (int i = 0; i < NSTEP; i++) bank[to][i] = clip[i]; memcpy(drums[to], drumClip, sizeof drumClip); for (Track& t : trk) std::copy(t.clip, t.clip + NSTEP, t.step[to]); undoPat = -1; snprintf(msg, sizeof msg, "PASTED TO %c", 'A' + to); }
        }
        else if (c == 8) {            // clear this pattern (or the one waiting to start)
            const int to = queue >= 0 ? queue : edit_;
            keepPattern(to);
            for (int i = 0; i < NSTEP; i++) { bank[to][i] = Step(); bank[to][i].rest = true; for (Track& t : trk) t.step[to][i] = noStep(); }
            memset(drums[to], 0, sizeof drums[to]);
            snprintf(msg, sizeof msg, "CLEARED %c  (Z: UNDO)", 'A' + to);
        }
        else if (c == 'z') {          // undo; again = redo
            if (patUndo < 0) snprintf(msg, sizeof msg, "NOTHING TO UNDO");
            else {
                for (int i = 0; i < NSTEP; i++) { std::swap(bank[patUndo][i], undoBass[i]); for (Track& t : trk) std::swap(t.step[patUndo][i], t.undo[i]); for (int d = 0; d < NDRUM; d++) std::swap(drums[patUndo][d][i], undoDrums[d][i]); }
                undoPat = -1; snprintf(msg, sizeof msg, "UNDO %c", 'A' + patUndo);
            }
        }
        return true;
    }

    // File screen. Only the play key falls through.
    bool fileKey(char c, bool repeat) {
        if (c == ' ' && fileMode == FM_LIST && !repeat) return false;
        if (repeat || !c || fileReq != F_NONE) return true;
        msg[0] = 0;
        const std::string cur = files.empty() ? "" : files[clampi(fileSel, 0, (int)files.size() - 1)];
        auto ask = [&](FileOp op, const std::string& arg) { fileReq = op; fileArg = arg; fileMode = FM_LIST; };
        switch (fileMode) {
            case FM_NAME:
                if (c == 27) fileMode = FM_LIST;
                else if (c == 8) { if (!typed.empty()) typed.pop_back(); }
                else if (c == '\n') {
                    if (!goodName(typed)) break;
                    if (typed != projName && std::find(files.begin(), files.end(), typed) != files.end()) fileMode = FM_OVERWRITE;
                    else ask(F_SAVE, typed);
                }
                else { const char k = c == ' ' ? '-' : c; if (goodName(std::string(1, k)) && typed.size() < 16) typed += k; }
                return true;
            case FM_OVERWRITE: if (c == 'y') ask(F_SAVE, typed); else fileMode = FM_NAME; return true;
            case FM_DELETE: if (c == 'y') ask(F_DELETE, cur); else fileMode = FM_LIST; return true;
        }
        switch (c) {
            case 27: case 'r': case 'p': fileView = false; break;
            case 'f': case '.': if (fileSel > 0) fileSel--; break;
            case 'x': case ',': if (fileSel + 1 < (int)files.size()) fileSel++; break;
            case '\n': if (!cur.empty()) ask(F_LOAD, cur); break;
            case 's': if (!projName.empty()) { ask(F_SAVE, projName); break; }      // not named yet: ask
            case 'a': typed = ""; fileMode = FM_NAME; break;
            case 'n': ask(F_NEW, ""); break;
            case 'u': ask(F_UNDO, ""); break;
            case 'm': ask(F_MIDI, projName); break;      // export
            case 'w': if (wavPct < 0) ask(F_WAV, projName); break;
            case 8: if (!cur.empty()) fileMode = FM_DELETE; break;
        }
        return true;
    }

    void muteKey(char c) {
        if (c == 'n') { bassMute = !bassMute; snprintf(msg, sizeof msg, bassMute ? "303 OFF" : "303 ON"); }
        else if (c == 'l' || c == 'o') { const int t = c == 'o'; trk[t].mute = !trk[t].mute; if (trk[t].mute) leadOff(t); snprintf(msg, sizeof msg, "LEAD%d %s", t + 1, trk[t].mute ? "OFF" : "ON"); }
        else { drumMute = !drumMute; snprintf(msg, sizeof msg, drumMute ? "DRUMS OFF" : "DRUMS ON"); }
    }
    // Lead screen. Knob, tempo, step, settings, pattern and play keys fall through.
    bool leadKey(char c, bool repeat) {
        static const char* keys = "awsedftgyhujkolp";
        const char* q = c ? strchr(keys, c) : nullptr;
        if (!q && !strchr("bvxnmq\n\b", c) && c != 'i') return false;      // I: harmony or chord
        if (!c) return false;
        if (repeat) return true;
        Track& t = trk[leadNo];
        Step& s = t.step[edit_][cursor];
        const bool go = advance;
        auto hear = [&] { if (!playing) { leadOn(leadNo, s.note, s.chord, s.acc); t.offIn = SR / (leadNo ? 2 : 4); } };
        if (q) { s.note = clampi(60 + 12 * t.oct + (int)(q - keys), 24, 108); s.rest = s.slide = false; s.chord = t.chord; hear(); if (go) cursor = (cursor + 1) % NSTEP; return true; }
        switch (c) {
            case 'b': s.slide = !s.slide; s.rest = true; s.acc = false; if (go) cursor = (cursor + 1) % NSTEP; break;
            case 'v': s.slide = s.acc = false; s.rest = true; if (go) cursor = (cursor + 1) % NSTEP; break;
            case 'x': if (!s.rest && !s.slide) s.acc = !s.acc; break;
            case 'n': t.oct = clampi(t.oct - 1, -2, 2); break;
            case 'm': t.oct = clampi(t.oct + 1, -2, 2); break;
            case 'i': t.chord = ((!s.rest ? s.chord : t.chord) + 1) % (leadNo ? NCHORD : NHARM); if (!s.rest) { s.chord = t.chord; hear(); } break;      // this step's, and the next notes'
            case 'q': case 8: t.wave = (t.wave + (c == 8 ? NLEAD - 1 : 1)) % NLEAD;      // Backspace: the sound before
                if (!playing) { for (Lead& v : syn[leadNo]) v.wave = t.wave; leadOn(leadNo, 60 + 12 * t.oct, t.chord, false); t.offIn = SR / (leadNo ? 2 : 3); } break;
            case '\n': advance = !advance; break;
        }
        return true;
    }
    // Drum screen. Tempo and play keys fall through.
    bool drumKey(char c, bool repeat) {
        if (c == ',' || c == '.' || (c == ' ' && !repeat)) return false;
        if (repeat || !c) return true;
        msg[0] = 0;
        auto& t = drums[edit_];
        auto keep = [&] { memcpy(drumUndo, t, sizeof drumUndo); undoPat = edit_; };
        if (c >= '1' && c <= '8') { drumSel = c - '1'; drumKit.hit(drumSel, 0.8f); return true; }
        if (c == '9' || c == '0') { drumLevel = clampi(drumLevel + (c == '0' ? 5 : -5), 0, 100); snprintf(msg, sizeof msg, "DRUM LEVEL %d", drumLevel); return true; }
        static const char* steps = "qwertyuiasdfghjk";
        if (const char* q = strchr(steps, c)) {        // off > hit > accent > off
            keep();
            uint8_t& s = t[drumSel][q - steps]; s = (s + 1) % 3;
            if (s && !playing) drumKit.hit(drumSel, s == 2 ? 1.0f : 0.7f);
            return true;
        }
        switch (c) {
            case 'n': case 'm': case 'l': case 'o': muteKey(c); break;
            case 'b': rowMute[drumSel] = !rowMute[drumSel]; snprintf(msg, sizeof msg, "%s %s", kDrumName[drumSel], rowMute[drumSel] ? "OFF" : "ON"); break;
            case 8: keep(); memset(t[drumSel], 0, NSTEP); snprintf(msg, sizeof msg, "CLEARED %s  (Z: UNDO)", kDrumName[drumSel]); break;
            case 'z':          // undo; again = redo
                if (undoPat != edit_) { snprintf(msg, sizeof msg, "NOTHING TO UNDO"); break; }
                for (int d = 0; d < NDRUM; d++) for (int i = 0; i < NSTEP; i++) std::swap(t[d][i], drumUndo[d][i]);
                snprintf(msg, sizeof msg, "UNDO"); break;
            case 'x': keep(); beat = (beat + 1) % 4; loadBeat(beat); break;
        }
        return true;
    }
    void loadBeat(int n) {      // ready-made beats to start from
        static const char* name[4] = {"FOUR ON THE FLOOR", "ACID HOUSE", "TECHNO", "BREAKBEAT"};
        static const char* b[4][NDRUM] = {
            {"2000200020002000", "", "", "", "0010001000100010", "", "", ""},
            {"2000200020002000", "", "0000200000002000", "1101110111011101", "0010001000100010", "", "", ""},
            {"2000200020002001", "", "0000100000001000", "1111111111111111", "0010001000100010", "0000000100000010", "0000000000010000", ""},
            {"2000001000200000", "0000200100002000", "", "1010101010101010", "0000000000000010", "", "", "1000000000000000"}};
        auto& t = drums[edit_]; memset(t, 0, sizeof drumClip);
        for (int d = 0; d < NDRUM; d++) for (int i = 0; b[n][d][i]; i++) t[d][i] = b[n][d][i] - '0';
        snprintf(msg, sizeof msg, "%s  (Z: UNDO)", name[n]);
    }

    void settingsKey(char c) {
        if (assignView) { assignKey(c); return; }
        const int step = (c == 'c' || c == '=') ? 1 : (c == 'z' || c == '-') ? -1 : 0;
        if (c == 'f') sel = clampi(sel - 1, 0, kSettingRows - 1);
        else if (c == 'x') sel = clampi(sel + 1, 0, kSettingRows - 1);
        else if (c == 'p' || c == 'i' || c == '\t' || c == 27) { settings = false; dirty = true; }
        else if (step) adjust(step);
        else if (c == '\n') { if (sel == 3) { assignView = true; touched = false; assignMsg[0] = 0; fnSel = 0; } else adjust(1); }
    }
    void adjust(int d) {
        switch (sel) {
            case 0: midi.on = !midi.on; break;
            case 1: midi.channel = (midi.channel + d + 17) % 17; break;
            case 2: midi.notes = !midi.notes; break;
            case 4: setVolumeDb(volumeDb + d); break;
            case 5: output = (output + d + 3) % 3; break;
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
        const double len = SR * 60.0 / (bpm * 4.0) * (stepIdx % 2 ? 100 - swing : swing) / 50.0;      // swing: the first of each two steps takes longer
        clock += 1.0;
        for (int t = 0; t < NTRK; t++) if (trk[t].gate && clock >= len * 0.8) { trk[t].gate = false; if (!nextLeadHolds(t)) leadOff(t); }
        if (clock >= len) { clock -= len; if (clock > len) clock = 0; startStep((stepIdx + 1) % NSTEP); }
        else if (held >= 0 && !bank[play][stepIdx].slide && clock >= len * 0.6) { synth.noteOn(held, 0, 0); held = -1; }
    }
    void startStep(int i) {
        stepIdx = i;
        const bool legato = held >= 0 && bank[play][(i + NSTEP - 1) % NSTEP].slide;   // before a pattern change
        if (i == 0) {                                                                   // a new bar
            if (songMode) { if (songLen) { songPos = (songPos + 1) % songLen; play = song[songPos]; } }
            else if (queue >= 0) { const int q = queue; queue = -1; select(q); }
        }
        if (!drumMute) for (int d = 0; d < NDRUM; d++) if (const int v = drums[play][d][i]) if (!rowMute[d]) drumKit.hit(d, v == 2 ? 1.0f : 0.7f);
        for (int t = 0; t < NTRK; t++) {
            const Step& m = trk[t].step[play][i];
            trk[t].gate = true; trk[t].offIn = 0;
            if (trk[t].mute || (m.rest && !m.slide)) leadOff(t);
            else if (!m.slide) leadOn(t, m.note, m.chord, m.acc);
        }
        const Step& s = bank[play][i];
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
    void renderAssign(const Canvas& c) const;
    void renderPatterns(const Canvas& c) const;
    void renderDrums(const Canvas& c) const;
    void renderFiles(const Canvas& c) const;
    static uint32_t mix(uint32_t a, uint32_t b, float t) {
        auto ch = [&](int sh) { return (uint32_t)(((a >> sh) & 255) * (1 - t) + ((b >> sh) & 255) * t) & 255; };
        return (ch(16) << 16) | (ch(8) << 8) | ch(0);
    }
};

inline void AcidZero::render(uint32_t* px) const {
    const bool L = leadView, two = L && leadNo;        // the leads use the same panel, in blue and purple
    const Track& T = trk[leadNo];
    const Step* pat = L ? T.step[edit_] : this->pat; const float* knob = L ? T.knob : this->knob;
    const uint32_t INK = 0x2A2B2D, ORANGE = two ? 0x8A4FD0 : L ? 0x1B74C4 : 0xE0551A, LEDON = 0xFF2E1E, LEDOFF = 0x5A1A14, STRIP = 0x2B2C2E;
    Canvas c{px};
    if (fileView && !settings) { renderFiles(c); return; }
    if (patView && !settings) { renderPatterns(c); return; }
    if (drumView && !settings) { renderDrums(c); return; }
    for (int y = 0; y < H; y++) { uint32_t col = mix(two ? 0xEAE2F4 : L ? 0xDCE8F2 : 0xE2E4E6, two ? 0xC6B4DE : L ? 0xABC2D6 : 0xBFC2C5, y < 76 ? y / 76.f : 1.f); c.rect(0, y, W, 1, col); }

    // ---- knob row ----
    static const char* labels[2][6] = {{"CUTOFF", "RESO", "ENVMOD", "DECAY", "ACCENT", "TEMPO"}, {"TONE", "LENGTH", "VIB", "ECHO", "LEVEL", "TEMPO"}};
    const char* const* label = labels[L];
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
        switch (L && i < 5 ? 9 : i) {
            case 0: snprintf(b, sizeof b, "%d", (int)std::lround(cutoffHz())); break;
            case 3: snprintf(b, sizeof b, "%dms", (int)std::lround(200 + knob[3] * 1800)); break;
            case 5: snprintf(b, sizeof b, "%d", bpm); break;
            default: snprintf(b, sizeof b, "%d", (int)std::lround(knob[i] * 100));
        }
        c.textc(cx, 50, b, ORANGE);
    }

    // ---- title / status row ----
    c.rect(4, 61, 80, 11, INK); c.text(8, 63, two ? "LEAD2" : L ? "LEAD1" : "ACIDZERO", two ? 0xC9A0FF : L ? 0x6FC0FF : ORANGE);
    char pl[2] = {(char)('A' + edit_), 0}; c.text(75, 63, pl, 0xFFFFFF);
    c.text(92, 63, L ? kLeadName[T.wave] : square ? "WAVE:SQR" : "WAVE:SAW", INK);
    char ob[16]; snprintf(ob, sizeof ob, "OCT%+d", L ? T.oct : octave); c.text(168, 63, ob, INK);
    c.text(210, 63, "ADV", advance ? ORANGE : 0xA6A9AC);
    c.rect(236, 61, 80, 11, INK);
    c.rect(241, 64, 6, 5, playing ? LEDON : LEDOFF);
    c.text(252, 63, playing ? "RUN " : "STOP", 0xE8E8E8);
    c.text(284, 63, "BPM", 0x9A9A9A);

    // ---- sequencer strip ----
    c.rect(0, 75, W, 95, STRIP);
    c.text(0, 131, "A", ORANGE); c.text(0, 141, two ? "C" : L ? "H" : "S", ORANGE);      // chord, harmony, slide
    static const char* nn[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (int i = 0; i < NSTEP; i++) {
        const int x0 = 8 + i * 19; const Step& s = pat[i];
        const bool here = playing && stepIdx == i && play == edit_;
        c.rect(x0 + 5, 79, 6, 3, here ? LEDON : LEDOFF);
        const int ky = 86, kh = 30;
        c.rect(x0, ky, 16, kh, s.rest ? 0x8C8F92 : 0xF2F2F2);
        c.rect(x0, ky + kh - 3, 16, 3, s.rest ? 0x6A6D70 : 0xA4A6A8);
        c.frame(x0, ky, 16, kh, 0x5A5C5E);
        if (L && s.slide) { c.rect(x0, ky, 16, kh, two ? 0x5A4080 : 0x2E5F8A); c.rect(x0 - 3, ky + 12, 22, 5, two ? 0xD2B4FF : 0x9AD4FF); }       // holds the note before it
        else if (s.rest) c.textc(x0 + 8, ky + 11, "-", 0x3A3C3E);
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
        if (!L) c.rect(x0 + 4, 141, 8, 6, s.slide ? 0xFFB02E : 0x4A3A16);
        else if (!s.rest) c.textc(x0 + 8, 140, (two ? kChordSign : kHarmSign)[s.chord], s.chord ? 0xFFB02E : 0x6A6D70);       // which chord
    }
    if (L) {
        char cb[32]; snprintf(cb, sizeof cb, two ? "I:CHORD %s" : "I:HARM %s", (two ? kChordName : kHarmName)[T.chord]);
        c.text(0, 153, cb, 0xFFB02E);
        c.text(128, 153, "B:HOLD V:RST X:ACC R:PAT", 0x9A9A9A);
        c.text(0, 161, two ? "A-P:NOTE Q:SOUND N M:OCT TAB:303 ENT:ADV" : "A-P:NOTE Q:SOUND NM:OCT TAB:LD2 ENT:ADV", 0x9A9A9A);
    }
    else c.text(0, 153, "Z C:STEP X:ACC V:REST B:SLD NM:OCT R:PAT", 0x9A9A9A);
    if (!L) c.text(0, 161, "A-P:NOTE Q:WAV TAB:DRUM I:SET fnFX:BPM", 0x9A9A9A);
    if (settings) renderSettings(c);
}

inline void AcidZero::renderSettings(const Canvas& c) const {
    c.rect(0, 0, W, H, 0x1E1F21);
    if (assignView) { renderAssign(c); return; }
    c.rect(0, 0, W, 11, 0x2A2B2D); c.text(4, 2, "SETTINGS", 0xE0551A);
    static const char* name[kSettingRows] = {"MIDI IN", "CHANNEL", "NOTES", "PADS/KNOBS", "VOLUME", "OUTPUT"};
    for (int i = 0; i < kSettingRows; i++) {
        const int y = 20 + i * 14; const bool on = i == sel;
        if (on) c.rect(0, y - 3, W, 14, 0x3A3C40);
        c.text(8, y, name[i], on ? 0xFFFFFF : 0xB0B3B6);
        char v[32] = "";
        switch (i) {
            case 0: snprintf(v, sizeof v, "%s", midi.on ? "ON" : "OFF"); break;
            case 1: if (midi.channel) snprintf(v, sizeof v, "%d", midi.channel); else snprintf(v, sizeof v, "OMNI"); break;
            case 2: snprintf(v, sizeof v, "%s", midi.notes ? "ON" : "OFF"); break;
            case 3: snprintf(v, sizeof v, mpdHere ? "MPD218... (Enter)" : "ASSIGN... (Enter)"); break;
            case 4: snprintf(v, sizeof v, "%d dB", volumeDb); break;
            case 5: snprintf(v, sizeof v, output == 0 ? (jack ? "AUTO (HEADPHONES)" : "AUTO (SPEAKER)") : output == 1 ? "SPEAKER" : "HEADPHONES"); break;
        }
        c.text(120, y, v, 0xE0551A);
    }
    c.rect(0, 137, W, 1, 0x3A3C40);
    char b[64]; snprintf(b, sizeof b, "last MIDI: %s", lastMidi);
    c.text(8, 141, b, 0xB0B3B6);
    c.text(8, 151, "F X:row   Z C:change   Enter:act", 0x8C8F92);
    c.text(8, 161, "Tab or Esc: close and save", 0x8C8F92);
}

// Assign screen: hit a pad or turn a knob, pick what it does, Enter.
inline void AcidZero::renderAssign(const Canvas& c) const {
    const uint32_t ORANGE = 0xE0551A, GREY = 0x8C8F92, YEL = 0xFFB02E;
    const auto& f = functions(); char b[64];
    c.rect(0, 0, W, 12, 0x2A2B2D); c.text(4, 2, "ASSIGN", ORANGE);
    const Bind* now = touched ? bindFor(touchNote, touchCh, touchNum, touchMpd) : nullptr;
    if (!touched) c.text(64, 2, "HIT A PAD OR TURN A KNOB", YEL);
    else {
        snprintf(b, sizeof b, "%s%s %d ch%d", touchMpd ? "MPD " : "", touchNote ? "PAD" : "KNOB", touchNum, touchCh + 1); c.text(64, 2, b, 0xFFFFFF);
        c.rect(208, 4, 104, 5, 0x1E1F21); c.rect(208, 4, touchVal * 104 / 127, 5, YEL);
        snprintf(b, sizeof b, "NOW: %s", now ? f[now->fn].name.c_str() : touchNote ? "NOT ASSIGNED (PLAYS NOTES)" : "NOT ASSIGNED"); c.text(4, 16, b, now ? YEL : GREY);
    }
    c.rect(0, 26, W, 1, 0x3A3C40);
    std::vector<int> list; int at = 0;
    for (int i = 0; i < (int)f.size(); i++) if (listed(i)) { if (i == fnSel) at = (int)list.size(); list.push_back(i); }
    const int rows = 10, n = (int)list.size(), top = std::max(0, std::min(at - rows / 2, n - rows));
    for (int r = top; r < n && r < top + rows; r++) {
        const int i = list[r], y = 30 + (r - top) * 11; const bool on = i == fnSel;
        if (on) c.rect(0, y - 2, W, 11, 0x4A2A1C);
        if (r == top || f[list[r - 1]].group != f[i].group) c.text(4, y, kGroupName[f[i].group], ORANGE);
        c.text(76, y, f[i].name.c_str(), on ? 0xFFFFFF : 0xB0B3B6);
        if (now && now->fn == i) c.text(68, y, "*", YEL);
        std::string who;
        for (const Bind& k : binds[shownSet()]) if (k.fn == i) { if (!who.empty()) who += ' '; who += (k.note ? "PAD" : "CC") + std::to_string(k.num); }
        if (who.size() > 13) who = who.substr(0, 12) + "+";
        c.text(W - 4 - 8 * (int)who.size(), y, who.c_str(), YEL);
    }
    if (assignMsg[0]) c.text(4, 142, assignMsg, YEL);
    else if (touched && touchMpd && touchNote && touchCh == 9 && touchNum >= 68 && touchNum < 84) { snprintf(b, sizeof b, "=BANK A PAD %d ON THE PATTERN SCREEN", touchNum - 67); c.text(4, 142, b, YEL); }
    else if (touched && touchMpd && touchNote && touchCh == 9 && touchNum >= 36 && touchNum < 52) c.text(4, 142, "PATTERN SCREEN: ASSIGN IT ON BANK C", YEL);
    c.text(0, 152, "F X:MOVE  Z C:GROUP  ENTER:ASSIGN", GREY);
    c.text(0, 161, "BKSP:CLEAR M:MPD218 U:UNDO TAB:BACK", GREY);
}

// File screen: the saved songs.
inline void AcidZero::renderFiles(const Canvas& c) const {
    const uint32_t ORANGE = 0xE0551A, GREY = 0x8C8F92, YEL = 0xFFB02E;
    auto up = [](std::string s) { for (char& k : s) if (k >= 'a' && k <= 'z') k -= 32; return s; };
    char b[64];
    c.rect(0, 0, W, H, 0x1E1F21);
    c.rect(0, 0, W, 12, 0x2A2B2D);
    c.text(4, 2, "FILES", ORANGE);
    snprintf(b, sizeof b, "NOW: %s", projName.empty() ? "(NO NAME YET)" : up(projName).c_str()); c.text(76, 2, b, 0xE8E8E8);
    const int rows = 10, n = (int)files.size(), top = std::max(0, std::min(fileSel - rows / 2, n - rows));
    if (!n) c.text(16, 50, "NO FILES YET - S SAVES THIS SONG", 0xB0B3B6);
    for (int i = top; i < n && i < top + rows; i++) {
        const int y = 17 + (i - top) * 12; const bool on = i == fileSel;
        if (on) c.rect(0, y - 2, W, 12, 0x4A2A1C);
        c.text(16, y, up(files[i]).c_str(), on ? 0xFFFFFF : 0xB0B3B6);
        if (files[i] == projName) c.text(4, y, "*", YEL);
    }
    if (n > rows) { snprintf(b, sizeof b, "%d/%d", fileSel + 1, n); c.text(W - 8 * (int)strlen(b) - 4, 17, b, GREY); }
    if (fileMode != FM_LIST) {
        c.rect(20, 52, 280, 50, 0x101113); c.frame(20, 52, 280, 50, YEL);
        const std::string cur = n ? files[clampi(fileSel, 0, n - 1)] : "";
        if (fileMode == FM_NAME) {
            c.text(30, 60, "NAME FOR THIS SONG", GREY);
            c.text(30, 74, (up(typed) + "_").c_str(), 0xFFFFFF);
            c.text(30, 88, "ENTER:SAVE  ESC:CANCEL", GREY);
        } else {
            snprintf(b, sizeof b, fileMode == FM_DELETE ? "DELETE %s ?" : "REPLACE %s ?", up(fileMode == FM_DELETE ? cur : typed).c_str());
            c.text(30, 64, b, 0xFFFFFF); c.text(30, 84, "Y:YES   ANY OTHER KEY:NO", GREY);
        }
    }
    if (wavPct >= 0) { snprintf(b, sizeof b, "MAKING THE WAV  %d%%", wavPct); c.text(0, 140, b, YEL); c.rect(176, 141, 140, 6, 0x36383B); c.rect(176, 141, wavPct * 140 / 100, 6, YEL); }
    else if (msg[0]) c.text(0, 140, msg, YEL);
    c.text(0, 150, "ENTER:LOAD S:SAVE A:SAVE AS N:NEW F X", GREY);
    c.text(0, 161, "BKSP:DEL U:UNDO M:MIDI W:WAV R:BACK", GREY);
}

// Drum screen: 8 drums x 16 steps, the steps on two rows of letter keys.
inline void AcidZero::renderDrums(const Canvas& c) const {
    const uint32_t BG = 0x1E1F21, ORANGE = 0xE0551A, GREY = 0x8C8F92, LED = 0xFF2E1E, YEL = 0xFFB02E;
    char b[64];
    c.rect(0, 0, W, H, BG);
    c.rect(0, 0, W, 12, 0x2A2B2D);
    c.text(4, 2, "DRUMS", ORANGE);
    char l[2] = {(char)('A' + edit_), 0}; c.text(52, 2, l, 0xFFFFFF);
    if (msg[0]) c.text(68, 2, msg, YEL);
    else {
        c.text(76, 2, "303", bassMute ? 0x55585B : 0xE8E8E8); c.text(108, 2, "DRUM", drumMute ? 0x55585B : 0xE8E8E8);
        c.text(148, 2, "L1", trk[0].mute ? 0x55585B : 0xE8E8E8); c.text(172, 2, "L2", trk[1].mute ? 0x55585B : 0xE8E8E8);
        c.rect(216, 3, 6, 5, playing ? LED : 0x5A1A14);
        c.text(226, 2, playing ? "RUN" : "STOP", 0xE8E8E8);
        snprintf(b, sizeof b, "BPM%d", bpm); c.text(268, 2, b, GREY);
    }
    const int gx = 48, cw = 17;
    for (int d = 0; d < NDRUM; d++) {
        const int y = 16 + d * 15; const bool on = d == drumSel, off = rowMute[d] || drumMute;
        if (on) c.rect(0, y - 1, gx - 4, 15, 0x4A2A1C);
        snprintf(b, sizeof b, "%d", d + 1); c.text(4, y + 3, b, ORANGE);
        c.text(18, y + 3, kDrumName[d], off ? 0x55585B : on ? 0xFFFFFF : 0xB0B3B6);
        for (int i = 0; i < NSTEP; i++) {
            const int x = gx + i * cw, v = drums[edit_][d][i];
            const bool here = playing && play == edit_ && stepIdx == i;
            uint32_t col = (i / 4) % 2 ? 0x2A2C2E : 0x36383B;
            if (here) col = 0x5A5C5E;
            c.rect(x, y, cw - 2, 13, col);
            if (v) c.rect(x + 2, y + 2, cw - 6, 9, off ? 0x6A6D70 : here ? 0xFFFFFF : v == 2 ? LED : ORANGE);
            if (v && v == 1 && !here) c.rect(x + 5, y + 5, cw - 12, 3, col);       // plain hit: hollow
        }
        if (on) c.frame(gx - 2, y - 1, NSTEP * cw + 2, 15, YEL);
    }
    static const char* k = "QWERTYUIASDFGHJK";
    for (int i = 0; i < NSTEP; i++) { char s[2] = {k[i], 0}; c.textc(gx + i * cw + 7, 138, s, i < 8 ? 0xFFFFFF : YEL); }
    c.text(4, 138, "STEP", GREY);
    c.text(0, 150, "1-8:DRUM 9 0:LEVEL X:BEAT BKSP:CLEAR", GREY);
    c.text(0, 161, "Z:UNDO B N M L O:MUTE TAB:LEAD ESC:PAT", GREY);
}

// Pattern screen: the 8 patterns and, in song mode, the list they play in.
inline void AcidZero::renderPatterns(const Canvas& c) const {
    const uint32_t BG = 0x1E1F21, BOX = 0x2F3134, ORANGE = 0xE0551A, GREY = 0x8C8F92, LED = 0xFF2E1E, YEL = 0xFFB02E;
    char b[64];
    c.rect(0, 0, W, H, BG);
    c.rect(0, 0, W, 12, 0x2A2B2D);
    c.text(4, 2, "PATTERNS", ORANGE);
    c.text(88, 2, "LIVE", songMode ? 0x55585B : 0xFFFFFF); c.text(128, 2, "SONG", songMode ? 0xFFFFFF : 0x55585B);
    c.rect(songMode ? 128 : 88, 10, 32, 2, ORANGE);
    if (sysVol >= 0) { snprintf(b, sizeof b, "VOL%d", sysVol); c.text(166, 2, b, 0xFFB02E); }
    c.rect(216, 3, 6, 5, playing ? LED : 0x5A1A14);
    c.text(226, 2, playing ? "RUN" : "STOP", 0xE8E8E8);
    snprintf(b, sizeof b, "BPM%d", bpm); c.text(268, 2, b, GREY);
    const bool blink = stepIdx % 4 < 2;
    for (int p = 0; p < NPAT; p++) {
        const int x = 4 + (p % 4) * 79, y = 15 + (p / 4) * 39, w = 75, h = 36;
        const bool on = p == play, q = p == queue && playing;
        c.rect(x, y, w, h, on ? 0x4A2A1C : BOX);
        if (on || q) { const uint32_t f = on ? ORANGE : blink ? YEL : 0x6A5526; c.frame(x, y, w, h, f); c.frame(x + 1, y + 1, w - 2, h - 2, f); }
        if (songMode && p == edit_) { c.frame(x, y, w, h, 0xFFFFFF); c.text(x + 18, y + 5, "*", 0xFFFFFF); }
        char l[2] = {(char)('A' + p), 0}; c.text(x + 5, y + 5, l, on ? 0xFFFFFF : q ? YEL : 0xB0B3B6);
        if (q) c.text(x + 38, y + 5, "NEXT", blink ? YEL : 0x6A5526);
        else if (on && playing) c.text(x + 38, y + 5, "PLAY", ORANGE);
        else if (p == edit_ && songMode) c.text(x + 38, y + 5, "EDIT", GREY);
        bool any = false;
        for (int i = 0; i < NSTEP; i++) {
            const Step& s = bank[p][i]; const int sx = x + 6 + i * 4;
            const bool now = on && playing && i == stepIdx;
            if (now) c.rect(sx, y + h - 5, 3, 2, LED);
            for (int d = 0; d < NDRUM; d++) if (drums[p][d][i]) any = true;
            if (drums[p][BD][i] && !now) c.rect(sx, y + h - 5, 3, 2, 0x6F7275);      // kick
            for (int t = NTRK - 1; t >= 0; t--) {       // leads: blue, purple
                const Step& m = trk[t].step[p][i];
                if (!m.rest || m.slide) any = true;
                if (!m.rest && !m.slide) c.rect(sx, y + h - 11 - std::min(12, std::max(0, (m.note - 48) * 12 / 48)), 3, 2, t ? 0xC08CFF : 0x5FB8FF);
            }
            if (s.rest) continue;
            any = true;
            const int py = y + h - 9 - std::min(12, std::max(0, (s.note - 24) * 12 / 48));
            c.rect(sx, py, s.slide ? 4 : 3, 3, now ? 0xFFFFFF : s.acc ? LED : on ? 0xFFC8A8 : 0xA4A6A8);
        }
        if (!any) c.textc(x + w / 2, y + 19, "empty", 0x55585B);
    }
    // what is on or muted (with its key), and the 303's knobs, which the number keys turn here
    const bool off[4] = {bassMute, drumMute, trk[0].mute, trk[1].mute};
    static const char* part[4] = {"N 303", "M DRM", "L LD1", "O LD2"};
    static const uint32_t pcol[4] = {0x8A3A18, 0x6B5320, 0x1B5C94, 0x5E3A94};
    for (int i = 0; i < 4; i++) {
        const int x = 3 + i * 79;
        if (off[i]) c.frame(x, 92, 77, 11, 0x6A2A22); else c.rect(x, 92, 77, 11, pcol[i]);
        c.text(x + 2, 94, part[i], off[i] ? 0x6A6D70 : 0xFFFFFF);
        if (off[i]) c.text(x + 44, 94, "MUTE", LED); else c.text(x + 58, 94, "ON", 0xFFFFFF);
    }
    snprintf(b, sizeof b, "CUT%d RES%d ENV%d DEC%d ACC%d", (int)std::lround(cutoffHz()), (int)std::lround(knob[1] * 100), (int)std::lround(knob[2] * 100), (int)std::lround(200 + knob[3] * 1800), (int)std::lround(knob[4] * 100));
    if (!mixView) c.text(4, 105, b, bassMute ? 0x8C8F92 : 0xFF9A6A);
    else {          // levels, each with the two number keys that set it
        const float lv[4] = {bassLevel, drumLevel / 100.f, trk[0].knob[4], trk[1].knob[4]};
        for (int i = 0; i < 4; i++) {
            const int x = 3 + i * 79;
            snprintf(b, sizeof b, "%d %d", i * 2 + 1, i * 2 + 2); c.text(x + 2, 105, b, YEL);
            c.rect(x + 29, 106, 22, 5, 0x36383B); c.rect(x + 29, 106, (int)std::lround(lv[i] * 22), 5, pcol[i] + 0x202020);
            snprintf(b, sizeof b, "%d", (int)std::lround(lv[i] * 100)); c.text(x + 53, 105, b, 0xFFFFFF);
        }
    }
    if (songMode) {
        for (int i = 0; i < MAXSONG; i++) {
            const int x = 4 + (i % 16) * 19 + (i % 16) / 4 * 2, y = 115 + (i / 16) * 16;
            const bool here = playing && i == songPos && i < songLen;
            c.rect(x, y, 17, 14, here ? ORANGE : BOX);
            if (i < songLen) { char l[2] = {(char)('A' + song[i]), 0}; c.text(x + 5, y + 3, l, here ? 0xFFFFFF : 0xE8E8E8); }
            if (i == songCur) c.frame(x - 1, y - 1, 19, 16, YEL);
        }
        c.text(0, 149, msg[0] ? msg : "A-H:ADD Z X:MOVE BKSP:DELETE ENTER:EDIT", msg[0] ? YEL : GREY);
        c.text(0, 160, mixView ? "J K:EDIT R:BACK 9 0:SWING TAB:LIVE W:MIX" : "J K:EDIT R:BACK S:FILES TAB:LIVE W:MIX", GREY);
    } else {
        if (msg[0]) c.text(4, 122, msg, YEL);
        else c.text(4, 122, playing ? "PRESS A-H: STARTS AT THE NEXT BAR" : "PRESS A-H TO CHOOSE A PATTERN", 0xB0B3B6);
        if (mixView) { snprintf(b, sizeof b, "9 0:SWING %d%%", swing); c.text(4, 138, b, YEL); }
        else c.text(0, 138, "BKSP:CLEAR  Z:UNDO", GREY);
        snprintf(b, sizeof b, "U I:KEY %s/%sm", kNote[key_], kNote[(key_ + 9) % 12]); c.text(176, 138, b, 0xFFB02E);
        c.text(0, 149, "A-H:PATTERN X:COPY V:PASTE NMLO:MUTE", GREY);
        c.text(0, 160, "SPACE:PLAY TAB:SONG S:FILES R:EDIT W:MIX", GREY);
    }
}

}  // namespace az
