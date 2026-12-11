// SPDX-License-Identifier: MIT
// Local addition: the song as a standard MIDI file or as a WAV file. In song mode the whole song, otherwise four times the pattern on screen.
// Both hold what would be heard: what is muted is left out.
#pragma once
#include "acidzero.hpp"
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace az {

inline std::vector<int> exportBars(const AcidZero& a) {      // the pattern of every bar
    if (a.songMode && a.songLen) return std::vector<int>(a.song, a.song + a.songLen);
    return std::vector<int>(4, a.edit_);
}

// ---- MIDI ----
class MidiTrack {
public:
    void note(int tick, int len, int ch, int num, int vel) {
        if (num < 0 || num > 127 || len < 1) return;
        ev_.push_back({tick, 1, {(char)(0x90 | ch), (char)num, (char)vel}}); ev_.push_back({tick + len, 0, {(char)(0x80 | ch), (char)num, 0}}); notes++;
    }
    void raw(int tick, std::string bytes) { ev_.push_back({tick, 1, std::move(bytes)}); }
    void meta(int tick, int type, const std::string& data) { raw(tick, std::string{(char)0xFF, (char)type} + vlq((unsigned)data.size()) + data); }
    std::string chunk(int end) {
        std::stable_sort(ev_.begin(), ev_.end(), [](const Ev& x, const Ev& y) { return x.tick != y.tick ? x.tick < y.tick : x.order < y.order; });       // note ends before the note that starts there
        std::string d; int at = 0;
        for (const Ev& e : ev_) { const int t = std::min(e.tick, end); d += vlq((unsigned)(t - at)) + e.bytes; at = t; }
        d += vlq((unsigned)(end - at)) + std::string("\xFF\x2F\0", 3);
        return "MTrk" + be((unsigned)d.size(), 4) + d;
    }
    static std::string be(unsigned v, int n) { std::string s; while (n--) s += (char)(v >> (n * 8) & 255); return s; }
    int notes = 0;
private:
    struct Ev { int tick, order; std::string bytes; };
    std::vector<Ev> ev_;
    static std::string vlq(unsigned v) { std::string s(1, (char)(v & 127)); while (v >>= 7) s.insert(s.begin(), (char)(0x80 | (v & 127))); return s; }
};

inline std::string midiFile(const AcidZero& a) {
    const int PPQ = 480, PAIR = PPQ / 2;                           // two steps = an eighth note
    const std::vector<int> bars = exportBars(a); const int n = (int)bars.size() * NSTEP, end = n * PAIR / 2;
    auto at = [&](int i) { return i / 2 * PAIR + (i % 2 ? (PAIR * a.swing + 50) / 100 : 0); };       // where step i starts
    auto len = [&](int i) { return at(i + 1) - at(i); };
    std::vector<std::string> chunks;
    MidiTrack head;
    head.meta(0, 3, a.projName.empty() ? "AcidZero" : a.projName);
    head.meta(0, 0x58, std::string{4, 2, 24, 8});
    head.meta(0, 0x51, MidiTrack::be((unsigned)std::lround(60000000.0 / a.bpm), 3));
    chunks.push_back(head.chunk(end));

    if (!a.bassMute) {
        MidiTrack t; t.meta(0, 3, "303"); t.raw(0, std::string{(char)0xC0, 38});                     // General MIDI: synth bass
        for (int i = 0; i < n; i++) {
            const Step& s = a.bank[bars[i / NSTEP]][i % NSTEP]; if (s.rest) continue;
            int l = len(i) * 6 / 10;
            if (s.slide) {      // runs into the next note, with the little overlap that makes a synth glide
                l = len(i);
                if (i + 1 < n) { const Step& next = a.bank[bars[(i + 1) / NSTEP]][(i + 1) % NSTEP]; if (!next.rest && next.note != s.note) l += 10; }
            }
            t.note(at(i), l, 0, s.note, s.acc ? 120 : 80);
        }
        if (t.notes) chunks.push_back(t.chunk(end));
    }
    if (!a.drumMute) {
        static const int gm[NDRUM] = {36, 38, 39, 42, 46, 45, 50, 49};
        MidiTrack t; t.meta(0, 3, "DRUMS");
        for (int i = 0; i < n; i++) for (int d = 0; d < NDRUM; d++) if (const int v = a.drums[bars[i / NSTEP]][d][i % NSTEP]) if (!a.rowMute[d]) t.note(at(i), 60, 9, gm[d], v == 2 ? 120 : 84);
        if (t.notes) chunks.push_back(t.chunk(end));
    }
    static const int program[NLEAD] = {81, 89, 45, 16, 80, 14, 48, 61, 4, 73, 84, 80, 0, 30};         // General MIDI, the nearest to each sound
    for (int k = 0; k < NTRK; k++) {
        const auto& T = a.trk[k]; if (T.mute) continue;
        auto step = [&](int i) -> const Step& { return T.step[bars[i / NSTEP]][i % NSTEP]; };
        MidiTrack t; t.meta(0, 3, k ? "LEAD 2" : "LEAD 1"); t.raw(0, std::string{(char)(0xC1 + k), (char)program[T.wave]});
        for (int i = 0; i < n; i++) {
            const Step& s = step(i); if (s.rest || s.slide) continue;
            int last = i; while (last + 1 < n && step(last + 1).slide) last++;                       // the steps that hold it
            const int l = at(last) + len(last) * 8 / 10 - at(i);
            int o[3]; a.harmony(k, s.note, s.chord, o);
            for (int v = 0; v < (k ? 3 : 2); v++) if (o[v] != 99) t.note(at(i), l, 1 + k, s.note + o[v], s.acc ? 120 : 90);
        }
        if (t.notes) chunks.push_back(t.chunk(end));
    }
    std::string f = "MThd" + MidiTrack::be(6, 4) + MidiTrack::be(1, 2) + MidiTrack::be((unsigned)chunks.size(), 2) + MidiTrack::be(PPQ, 2);
    for (const std::string& c : chunks) f += c;
    return f;
}

// ---- WAV ----
struct Snapshot { std::string state; int volumeDb = -6; bool bass = false, drum = false, lead[NTRK] = {}, row[NDRUM] = {}; };      // all that a copy needs to sound the same
inline Snapshot snapshot(const AcidZero& a) {
    Snapshot s; s.state = a.saveState(); s.volumeDb = a.volumeDb; s.bass = a.bassMute; s.drum = a.drumMute;
    for (int t = 0; t < NTRK; t++) s.lead[t] = a.trk[t].mute;
    for (int d = 0; d < NDRUM; d++) s.row[d] = a.rowMute[d];
    return s;
}
// Plays a copy of the song into the file (the headphone mix, 16 bit stereo). progress gets 0-100 and returns false to give up.
inline bool writeWav(const Snapshot& s, FILE* f, const std::function<bool(int)>& progress) {
    auto a = std::make_unique<AcidZero>();
    for (size_t i = 0; i < s.state.size();) { const size_t e = s.state.find('\n', i); a->loadLine((s.state.substr(i, e - i) + "\n").c_str()); if (e == std::string::npos) break; i = e + 1; }
    a->output = 2; a->setVolumeDb(s.volumeDb); a->bassMute = s.bass; a->drumMute = s.drum;
    for (int t = 0; t < NTRK; t++) a->trk[t].mute = s.lead[t];
    for (int d = 0; d < NDRUM; d++) a->rowMute[d] = s.row[d];
    if (!a->songLen) { a->songMode = false; a->select(a->edit_); }
    const long long total = (long long)std::floor(exportBars(*a).size() * NSTEP * (SR * 60.0 / (a->bpm * 4.0)));
    auto le = [](unsigned v, int n) { std::string b; for (int i = 0; i < n; i++) b += (char)(v >> (i * 8) & 255); return b; };
    auto header = [&](unsigned bytes) { return "RIFF" + le(36 + bytes, 4) + "WAVEfmt " + le(16, 4) + le(1, 2) + le(2, 2) + le(SR, 4) + le(SR * 4, 4) + le(4, 2) + le(16, 2) + "data" + le(bytes, 4); };
    if (fwrite(header(0).data(), 1, 44, f) != 44) return false;
    int16_t buf[2048]; long long done = 0;
    a->processStereo(buf, 1024); a->processStereo(buf, 1024); a->processStereo(buf, 1024); a->processStereo(buf, 1024);       // lets the mute levels settle, unheard
    a->togglePlay();
    while (done < total) {
        const int k = (int)std::min<long long>(1024, total - done); a->processStereo(buf, k); done += k;
        if (fwrite(buf, 4, k, f) != (size_t)k || !progress((int)(done * 99 / total))) return false;
    }
    a->togglePlay();
    for (int quiet = 0, tail = 0; quiet < SR / 4 && tail < SR * 6; tail += 1024) {                   // let it ring out
        a->processStereo(buf, 1024); int peak = 0; for (int16_t x : buf) peak = std::max(peak, std::abs((int)x));
        if (fwrite(buf, 4, 1024, f) != 1024 || !progress(99)) return false;
        done += 1024; quiet = peak < 40 ? quiet + 1024 : 0;
    }
    return fseek(f, 0, SEEK_SET) == 0 && fwrite(header((unsigned)(done * 4)).data(), 1, 44, f) == 44 && fflush(f) == 0;
}
}  // namespace az
