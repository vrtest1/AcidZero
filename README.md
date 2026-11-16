# AcidZero

An acid bass synthesizer with a 16-step sequencer for the Cardputer Zero (320x170 LCD, Linux arm64), with MIDI input.

![AcidZero](docs/acidzero-main.png)

[Settings screen](docs/acidzero-settings.png) · [video: playing, filter moved by MIDI CC](docs/acidzero-play.mp4)

## Controls

Parameters (hold a key to keep changing; it accelerates):

| Keys | Parameter |
| --- | --- |
| `1` / `2` | CUTOFF down / up |
| `3` / `4` | RESO |
| `5` / `6` | ENVMOD |
| `7` / `8` | DECAY |
| `9` / `0` | ACCENT |
| `,` / `.` | TEMPO (BPM 60-200) |

Sequencer:

| Keys | Does |
| --- | --- |
| `Z` / `C` | cursor to the previous / next step |
| `Q W E R T Y U I O A S D F G H J K L` | enter a note at the cursor (18 keys, a semitone apart) |
| `B` | SLIDE on this step on / off |
| `V` | REST on / off |
| `X` | ACCENT on / off |
| `N` | waveform (SAW / SQUARE) |
| `-` / `=` | octave down / up |
| `Space` | play / stop |
| `P` | settings |
| hold `Esc` (about 0.8 s) | quit |

## Settings and MIDI

`P` opens the settings (`F` / `X` choose a row, `Z` / `C` change the value, `Enter` acts, `P` or a tap on `Esc` closes). They are saved in `~/.config/acidzero/settings`.

| Row | Does |
| --- | --- |
| MIDI IN | MIDI input on / off |
| CHANNEL | Omni, or one channel 1-16 |
| NOTES | play from MIDI notes (while the sequencer is stopped) |
| CC CUTOFF, RESO, ENVMOD, DECAY, ACCENT, TEMPO | the controller number of each knob (defaults 74, 71, 12, 75, 76, 14); `Enter` starts learn: move a knob on your controller |
| VOLUME | output level, -30 to 0 dB |
| RESET CCs | back to the default numbers |

The last line shows the last MIDI message received. MIDI comes in through an ALSA sequencer port named "AcidZero", which connects itself to every MIDI source it finds
(USB class-compliant devices, network MIDI, virtual ports), also when they appear later. MIDI start / stop start and stop the sequencer.

## Build

Fetch the sound engine once, then build the device binary and the `.deb` with Docker:

```sh
./scripts/fetch_open303.sh
./tools/build_arm64.sh          # out/acidzero_arm64 and out/acidzero_0.2.0_arm64.deb
```

Install with `sudo dpkg -i out/acidzero_0.2.0_arm64.deb`; "AcidZero" appears in the launcher. A desktop build for trying it out (needs SDL2):

```sh
D=third_party/open303/Source/DSPCode
clang++ -O2 -std=c++17 -w -I$D $(sdl2-config --cflags) src/main_sdl.cpp $D/rosic_*.cpp $(sdl2-config --libs) -o out/acidzero_mac
```

## License

MIT, see [LICENSE](LICENSE). The sound engine is Open303 (MIT, Robin Schmidt), fetched at build time; other notices are in [NOTICE](NOTICE).

Made by Leo Kuroshita ([@kurogedelic](https://github.com/kurogedelic)).
