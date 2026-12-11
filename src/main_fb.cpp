// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Leo Kuroshita (@kurogedelic)
// Cardputer Zero build: LCD via /dev/fb0 (mmap), keyboard via evdev, sound via SDL2 (PipeWire).
// Pattern follows CardputerZero-Dev/apps/basic/src/fbdev.cpp. Hold Esc ~0.8 s to quit.
#include "acidzero.hpp"
#include "export.hpp"
#include "midi_alsa.hpp"
#include <atomic>
#include <thread>
#include <sys/resource.h>
#include <SDL.h>
#include <algorithm>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static az::AcidZero* g;
static void audio(void*, Uint8* s, int len) { g->processStereo((int16_t*)s, len / 4); }
static long long nowMs() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000; }

static char codeToChar(int c) {
    static const char d[] = "1234567890", q[] = "qwertyuiop", a[] = "asdfghjkl", z[] = "zxcvbnm";
    if (c >= KEY_1 && c <= KEY_0) return d[c - KEY_1];
    if (c >= KEY_Q && c <= KEY_P) return q[c - KEY_Q];
    if (c >= KEY_A && c <= KEY_L) return a[c - KEY_A];
    if (c >= KEY_Z && c <= KEY_M) return z[c - KEY_Z];
    switch (c) { case KEY_ENTER: return '\n'; case KEY_SPACE: return ' '; case KEY_COMMA: return ','; case KEY_DOT: return '.'; case KEY_MINUS: return '-'; case KEY_EQUAL: return '=';
        // Local change: this keyboard's sym-layer codes, by key legend (no EV_KEY for KEY_MINUS etc.)
        case KEY_TAB: return '\t'; case KEY_BACKSPACE: return 8; case KEY_LEFT: return 'z'; case KEY_RIGHT: return !g->patView || g->fileView || g->settings ? 'c' : g->songMode ? 'x' : 0;      // on the pattern screen C is a pattern
        case KEY_UP: return g->settings ? 'f' : '.'; case KEY_DOWN: return g->settings ? 'x' : ',';   // fn arrows
        case 71: return '-'; case 72: case 73: return '='; case 90: return ','; case 91: return '.'; }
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
        else if (sscanf(l, "volume_db=%d", &v) == 1) a.setVolumeDb(v); else if (sscanf(l, "output=%d", &v) == 1) a.output = std::max(0, std::min(2, v));
        else a.loadBind(l); }      // pad and knob assignments
    fclose(f);
}
static bool writeFile(const std::string& p, const std::string& s);
static void saveSettings(const az::AcidZero& a) {
    char b[160]; snprintf(b, sizeof b, "midi_on=%d\nmidi_notes=%d\nmidi_channel=%d\nvolume_db=%d\noutput=%d\n", a.midi.on, a.midi.notes, a.midi.channel, a.volumeDb, a.output);
    writeFile(settingsPath(), b + a.saveBinds());
}

// Local change: patterns, song and knobs, saved by themselves in ~/.config/acidzero/patterns.
static std::string patternsPath() { const char* h = getenv("HOME"); return std::string(h ? h : ".") + "/.config/acidzero/patterns"; }
static void loadPatterns(az::AcidZero& a) {
    FILE* f = fopen(patternsPath().c_str(), "r"); if (!f) return; char l[512];
    while (fgets(l, sizeof l, f)) a.loadLine(l);
    fclose(f);
}
static bool writeFile(const std::string& p, const std::string& s) {      // write beside it, then swap: a power cut never leaves half a file
    const std::string t = p + ".new";
    FILE* f = fopen(t.c_str(), "w"); if (!f) return false;
    bool ok = fwrite(s.data(), 1, s.size(), f) == s.size() && fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = fclose(f) == 0 && ok;
    return ok && rename(t.c_str(), p.c_str()) == 0;
}
static void savePatterns(const std::string& s) { writeFile(patternsPath(), s); }

// Named songs: ~/.config/acidzero/songs/NAME.acid, the same text as the patterns file.
static std::string songsDir() { const char* h = getenv("HOME"); const std::string d = std::string(h ? h : ".") + "/.config/acidzero/songs"; mkdir(d.c_str(), 0755); return d; }
static std::string songPath(const std::string& n) { return songsDir() + "/" + n + ".acid"; }
static std::vector<std::string> listSongs() {
    std::vector<std::string> out; DIR* d = opendir(songsDir().c_str()); if (!d) return out;
    while (dirent* e = readdir(d)) { std::string n = e->d_name; if (n.size() > 5 && n.compare(n.size() - 5, 5, ".acid") == 0) { n.resize(n.size() - 5); if (az::AcidZero::goodName(n)) out.push_back(n); } }
    closedir(d); std::sort(out.begin(), out.end()); return out;
}
static bool readFile(const std::string& p, std::string& s) {
    FILE* f = fopen(p.c_str(), "r"); if (!f) return false; char b[4096]; size_t n; s.clear();
    while ((n = fread(b, 1, sizeof b, f)) > 0 && s.size() < 100000) s.append(b, n);
    fclose(f); return s.compare(0, 17, "acidzero-patterns") == 0;
}
// MIDI and WAV files go to ~/Music/AcidZero, named after the song.
static std::string exportPath(const std::string& name, const char* ext) {
    const char* h = getenv("HOME"); std::string d = std::string(h ? h : ".") + "/Music"; mkdir(d.c_str(), 0755);
    d += "/AcidZero"; mkdir(d.c_str(), 0755);
    return d + "/" + (name.empty() ? "untitled" : name) + ext;
}
// The WAV is played into its file on a thread of its own, so that the music and the screen go on.
struct WavJob {
    std::thread th; std::atomic<int> pct{0}; std::atomic<bool> stop{false}, done{false}; bool ok = false; std::string name;
    bool busy() const { return th.joinable(); }
    void start(const az::Snapshot& s, const std::string& n) {
        name = n; pct = 0; stop = done = ok = false;
        th = std::thread([this, s] {
            setpriority(PRIO_PROCESS, 0, 10);                       // on Linux: this thread only
            const std::string path = exportPath(name, ".wav"), t = path + ".new";
            if (FILE* f = fopen(t.c_str(), "wb")) {
                ok = az::writeWav(s, f, [this](int p) { pct = p; return !stop; });
                ok = fsync(fileno(f)) == 0 && ok; ok = fclose(f) == 0 && ok;
                ok = ok && rename(t.c_str(), path.c_str()) == 0;
                if (!ok) unlink(t.c_str());
            }
            done = true;
        });
    }
    ~WavJob() { stop = true; if (th.joinable()) th.join(); }
} static wavJob;
static std::string upper(std::string s) { for (char& c : s) if (c >= 'a' && c <= 'z') c -= 32; return s; }
// Do what the file screen asked for. Loading and NEW first put the current song in "before-load", which UNDO swaps back.
template <class L> static void fileWork(az::AcidZero& a, L locked) {
    const std::string backup = patternsPath() + ".before-load"; std::string now, text, msg; const std::string n = a.fileArg;
    locked([&] { now = a.saveState(); });
    auto put = [&](const std::string& t) { a.clearProject(); for (size_t i = 0; i < t.size();) { size_t e = t.find('\n', i); if (e == std::string::npos) e = t.size(); a.loadLine((t.substr(i, e - i) + "\n").c_str()); i = e + 1; } };
    switch (a.fileReq) {
        case az::AcidZero::F_SAVE: {
            const std::string old = a.projName;
            locked([&] { a.projName = n; now = a.saveState(); });
            if (writeFile(songPath(n), now)) msg = "SAVED " + upper(n); else { locked([&] { a.projName = old; }); msg = "COULD NOT SAVE"; }
            break; }
        case az::AcidZero::F_LOAD:
            if (!readFile(songPath(n), text)) msg = "CANNOT READ " + upper(n);
            else if (!writeFile(backup, now)) msg = "COULD NOT KEEP THE OLD SONG";
            else { locked([&] { put(text); a.projName = n; }); msg = "LOADED " + upper(n); }
            break;
        case az::AcidZero::F_NEW:
            if (!writeFile(backup, now)) msg = "COULD NOT KEEP THE OLD SONG";
            else { locked([&] { a.clearProject(); }); msg = "NEW SONG  (U: UNDO)"; }
            break;
        case az::AcidZero::F_UNDO:
            if (!readFile(backup, text)) msg = "NOTHING TO UNDO";
            else if (!writeFile(backup, now)) msg = "COULD NOT KEEP THE OLD SONG";
            else { locked([&] { put(text); }); msg = "BACK TO THE SONG BEFORE"; }
            break;
        case az::AcidZero::F_DELETE: msg = rename(songPath(n).c_str(), (songPath(n) + ".deleted").c_str()) == 0 ? "DELETED " + upper(n) : "COULD NOT DELETE"; break;
        case az::AcidZero::F_MIDI:
            locked([&] { text = az::midiFile(a); });
            msg = writeFile(exportPath(n, ".mid"), text) ? upper(n.empty() ? "untitled" : n) + ".MID IS IN MUSIC/ACIDZERO" : "COULD NOT WRITE THE MIDI FILE"; break;
        case az::AcidZero::F_WAV:
            if (!wavJob.busy()) { az::Snapshot s; locked([&] { s = az::snapshot(a); a.wavPct = 0; }); wavJob.start(s, n); }
            break;
        default: break;
    }
    const std::vector<std::string> list = listSongs();
    locked([&] { a.fileDone(msg.empty() ? nullptr : msg.c_str(), list); });
}

// System (PipeWire) volume: change it by 5 % (dir 1 / -1) or just read it (0). -> percent, -1 = unknown.
static int systemVolume(int dir) {
    const char* cmd = dir > 0 ? "wpctl set-volume -l 1.0 @DEFAULT_AUDIO_SINK@ 5%+ 2>/dev/null; wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null"
                    : dir < 0 ? "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%- 2>/dev/null; wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null"
                    : "wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null";
    FILE* f = popen(cmd, "r"); if (!f) return -1;
    float v; const int n = fscanf(f, "Volume: %f", &v); pclose(f);
    return n == 1 ? (int)(v * 100 + 0.5f) : -1;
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
    loadPatterns(a);
    if (getenv("ACIDZERO_OPEN_SETTINGS")) a.settings = true;     // test aid: start with the settings screen open
    pickSpeaker(); SDL_Init(SDL_INIT_AUDIO);
    SDL_AudioSpec want{}, have{}; want.freq = az::SR; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = audio;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!dev) fprintf(stderr, "audio: %s (running silent)\n", SDL_GetError()); else SDL_PauseAudioDevice(dev, 0);
    az::MidiIn midiIn;       // the audio callback runs on another thread: take the audio lock around every call into the synth
    auto locked = [&](auto fn) { if (dev) SDL_LockAudioDevice(dev); fn(); if (dev) SDL_UnlockAudioDevice(dev); };
    const bool dbg = getenv("ACIDZERO_MIDI_DEBUG") != nullptr;     // test aid: log the MIDI events and the knob they moved
    midiIn.onCC = [&](int ch, int cc, int val, bool mpd) { locked([&] { a.mpd = mpd; a.midiCC(ch, cc, val); }); if (dbg) fprintf(stderr, "CC ch%d cc%d=%d -> cutoff %.2f reso %.2f envmod %.2f decay %.2f accent %.2f bpm %d\n", ch + 1, cc, val, a.knob[0], a.knob[1], a.knob[2], a.knob[3], a.knob[4], a.bpm); };
    midiIn.onNote = [&](int ch, int note, int vel, bool mpd) { locked([&] { a.mpd = mpd; a.midiNote(ch, note, vel); }); if (dbg) fprintf(stderr, "NOTE ch%d %d vel %d\n", ch + 1, note, vel); };
    midiIn.onStartStop = [&](bool st) { locked([&] { a.midiStartStop(st); }); };
    midiIn.onMpd = [&](bool here) { locked([&] { a.mpdHere = here; }); };
    if (!midiIn.start()) fprintf(stderr, "midi: no ALSA sequencer (MIDI input off)\n");
    if (getenv("ACIDZERO_AUTOPLAY")) { if (dev) SDL_LockAudioDevice(dev); a.togglePlay(); if (dev) SDL_UnlockAudioDevice(dev); }     // test aid: start the sequencer
    const int jackFd = ::open("/dev/input/by-path/platform-sound-event", O_RDONLY | O_NONBLOCK);      // local change: headphone socket
    auto plugged = [&] { unsigned char b[SW_MAX / 8 + 1] = {}; return jackFd >= 0 && ioctl(jackFd, EVIOCGSW(sizeof b), b) >= 0 && (b[SW_HEADPHONE_INSERT / 8] >> (SW_HEADPHONE_INSERT % 8) & 1); };
    a.jack = plugged(); long long jackT = 0;
    int kbd = openKbd(); if (kbd < 0) fprintf(stderr, "keys: no keyboard found\n");

    static uint32_t px[az::W * az::H], shown[az::W * az::H]; memset(shown, 0xFF, sizeof shown);
    std::string saved = a.saveState(), seen = saved; long long checkT = 0;
    a.sysVol = systemVolume(0); long long volUntil = 0;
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
                    if (ev[i].code == KEY_VOLUMEDOWN || ev[i].code == KEY_VOLUMEUP) {     // Local change: fn+S / fn+D = system volume
                        if (ev[i].value == 1) { a.sysVol = systemVolume(ev[i].code == KEY_VOLUMEUP ? 1 : -1); volUntil = nowMs() + 1500; }
                        continue;
                    }
                    char c = codeToChar(ev[i].code); if (!c) continue;
                    if (ev[i].value == 0) { if (dev) SDL_LockAudioDevice(dev); a.keyUp(c); if (dev) SDL_UnlockAudioDevice(dev); continue; }
                    if (dev) SDL_LockAudioDevice(dev); a.key(c, ev[i].value == 2); if (dev) SDL_UnlockAudioDevice(dev);
                }
            }
        } else usleep(15000);
        locked([&] { a.pump(); });       // keys pressed by MIDI pads
        if (a.fileReq != az::AcidZero::F_NONE) fileWork(a, locked);
        if (wavJob.busy()) {
            const bool done = wavJob.done; if (done) wavJob.th.join();
            locked([&] { a.wavPct = done ? -1 : (int)wavJob.pct;
                if (done && a.fileView) snprintf(a.msg, sizeof a.msg, "%s", wavJob.ok ? (upper(wavJob.name.empty() ? "untitled" : wavJob.name) + ".WAV IS IN MUSIC/ACIDZERO").c_str() : "COULD NOT WRITE THE WAV FILE"); });
        }
        if (a.dirty) { a.dirty = false; saveSettings(a); }
        long long t = nowMs();
        if (t - jackT >= 500) { jackT = t; const bool j = plugged(); if (j != a.jack) locked([&] { a.jack = j; }); }
        if (t - checkT >= 2000) {       // save once nothing has changed for 2 s
            checkT = t; std::string s; locked([&] { s = a.saveState(); });
            if (s == seen && s != saved) { savePatterns(s); saved = s; }
            seen = s;
        }
        if (escDown && t - escSince >= 800) quit = true;
        if (t - last >= 33) {
            last = t;
            if (dev) SDL_LockAudioDevice(dev); a.render(px); if (t < volUntil) a.renderVolume(px); if (dev) SDL_UnlockAudioDevice(dev);
            for (int y = 0; y < az::H; y++) {
                const uint32_t* row = &px[y * az::W]; if (!memcmp(row, &shown[y * az::W], az::W * 4)) continue;
                memcpy(&shown[y * az::W], row, az::W * 4);
                uint8_t* d = mem + (size_t)(v.yoffset + oy + y) * x.line_length + (size_t)(v.xoffset + ox) * bpp;
                if (bpp == 2) { uint16_t* o = (uint16_t*)d; for (int i = 0; i < az::W; i++) o[i] = (uint16_t)pack(row[i]); }
                else { uint32_t* o = (uint32_t*)d; for (int i = 0; i < az::W; i++) o[i] = pack(row[i]); }
            }
        }
    }
    { std::string s; locked([&] { s = a.saveState(); }); if (s != saved) savePatterns(s); }
    for (int y = 0; y < az::H; y++) memset(mem + (size_t)(v.yoffset + oy + y) * x.line_length + (size_t)(v.xoffset + ox) * bpp, 0, az::W * bpp);
    if (dev) SDL_CloseAudioDevice(dev);
    return 0;
}
