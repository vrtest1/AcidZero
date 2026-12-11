// SPDX-License-Identifier: MIT
// Local addition: the list of things a MIDI pad, key or knob can be assigned to.
// The ids are what the settings file holds: never change one, or the assignments people have made are lost.
#pragma once
#include <string>
#include <vector>

namespace az {
enum FnGroup { G_KNOB, G_PAD, G_DRUM, G_PLAY, G_PATTERN, G_MUTE, G_SCREEN, G_STEP, G_KEY, NGROUP };
static const char* const kGroupName[NGROUP] = {"KNOBS", "PADS", "DRUMS", "PLAY", "PATTERNS", "MUTES", "SCREENS", "STEPS", "KEYS"};
enum FnKind { FK_PARAM, FK_SCREENKNOB, FK_DRUM, FK_PLAY, FK_TAP, FK_BPM, FK_SOUND, FK_PATTERN, FK_MUTE, FK_DRUMMUTE, FK_SCREEN, FK_STEP, FK_KEY, FK_SCREENPAD };
struct Fn { std::string id, name; int group, kind, arg; };
// What FK_PARAM's arg means: 0-4 the 303's knobs, then these, then five knobs for each lead.
enum { P_BASSLEVEL = 5, P_DRUMLEVEL, P_TEMPO, P_SWING, P_LEAD1, P_LEAD2 = P_LEAD1 + 5 };

struct Bind { bool note; int ch, num, fn; };     // ch 0-15, or -1 = any channel; num: the note or controller number

inline const std::vector<Fn>& functions() {
    static const std::vector<Fn> all = [] {
        std::vector<Fn> v; auto n = [](int i) { return std::to_string(i); };
        for (int i = 0; i < 6; i++) v.push_back({"sknob" + n(i + 1), "SCREEN KNOB " + n(i + 1), G_KNOB, FK_SCREENKNOB, i});      // whatever knob is on screen
        static const char* p[][2] = {{"cutoff", "303 CUTOFF"}, {"reso", "303 RESO"}, {"envmod", "303 ENVMOD"}, {"decay", "303 DECAY"}, {"accent", "303 ACCENT"}, {"basslevel", "303 LEVEL"}, {"drumlevel", "DRUM LEVEL"}, {"tempo", "TEMPO"}, {"swing", "SWING"}};
        for (int i = 0; i < P_LEAD1; i++) v.push_back({p[i][0], p[i][1], G_KNOB, FK_PARAM, i});
        static const char* lk[5][2] = {{"tone", "TONE"}, {"length", "LENGTH"}, {"vib", "VIB"}, {"echo", "ECHO"}, {"level", "LEVEL"}};
        for (int t = 0; t < 2; t++) for (int i = 0; i < 5; i++) v.push_back({"lead" + n(t + 1) + lk[i][0], "LEAD" + n(t + 1) + " " + lk[i][1], G_KNOB, FK_PARAM, P_LEAD1 + t * 5 + i});
        for (int i = 0; i < 16; i++) v.push_back({"spad" + n(i + 1), "SCREEN PAD " + n(i + 1), G_PAD, FK_SCREENPAD, i});      // notes or drums
        for (int d = 0; d < NDRUM; d++) v.push_back({"drum" + n(d + 1), std::string("DRUM ") + kDrumName[d], G_DRUM, FK_DRUM, d});
        v.push_back({"play", "PLAY / STOP", G_PLAY, FK_PLAY, 0});
        v.push_back({"tap", "TAP TEMPO", G_PLAY, FK_TAP, 0});
        v.push_back({"bpmdown", "TEMPO -1", G_PLAY, FK_BPM, -1});
        v.push_back({"bpmup", "TEMPO +1", G_PLAY, FK_BPM, 1});
        v.push_back({"wave", "303 WAVE", G_PLAY, FK_SOUND, 0});
        v.push_back({"sound1", "LEAD1 SOUND", G_PLAY, FK_SOUND, 1});
        v.push_back({"sound2", "LEAD2 SOUND", G_PLAY, FK_SOUND, 2});
        for (int i = 0; i < 8; i++) v.push_back({std::string("pat") + (char)('a' + i), std::string("PATTERN ") + (char)('A' + i), G_PATTERN, FK_PATTERN, i});
        static const char* m[4] = {"303", "DRUMS", "LEAD1", "LEAD2"};
        for (int i = 0; i < 4; i++) v.push_back({"mute" + n(i + 1), std::string("MUTE ") + m[i], G_MUTE, FK_MUTE, i});
        for (int d = 0; d < NDRUM; d++) v.push_back({"drummute" + n(d + 1), std::string("MUTE ") + kDrumName[d], G_MUTE, FK_DRUMMUTE, d});
        static const char* s[6][2] = {{"next", "NEXT SCREEN"}, {"303", "SCREEN 303"}, {"drums", "SCREEN DRUMS"}, {"lead1", "SCREEN LEAD1"}, {"lead2", "SCREEN LEAD2"}, {"patterns", "SCREEN PATTERNS"}};
        for (int i = 0; i < 6; i++) v.push_back({std::string("screen-") + s[i][0], s[i][1], G_SCREEN, FK_SCREEN, i - 1});
        v.push_back({"mixer", "MIXER", G_SCREEN, FK_SCREEN, 5});
        for (int i = 0; i < 16; i++) v.push_back({"step" + n(i + 1), "STEP " + n(i + 1), G_STEP, FK_STEP, i});
        static const char* ks[6][2] = {{"key-space", "KEY SPACE"}, {"key-enter", "KEY ENTER"}, {"key-tab", "KEY TAB"}, {"key-backspace", "KEY BACKSPACE"}, {"key-bpmdown", "KEY fn+X"}, {"key-bpmup", "KEY fn+F"}};
        static const char kc[6] = {' ', '\n', '\t', 8, ',', '.'};
        for (int i = 0; i < 6; i++) v.push_back({ks[i][0], ks[i][1], G_KEY, FK_KEY, kc[i]});
        for (const char* c = "1234567890abcdefghijklmnopqrstuvwxyz"; *c; c++) v.push_back({std::string("key-") + *c, std::string("KEY ") + (char)(*c >= 'a' ? *c - 32 : *c), G_KEY, FK_KEY, *c});
        return v;
    }();
    return all;
}
inline int functionById(const std::string& id) { const auto& f = functions(); for (size_t i = 0; i < f.size(); i++) if (f[i].id == id) return (int)i; return -1; }
}  // namespace az
