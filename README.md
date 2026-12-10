# AcidZero (fork with drums, leads, chords and songs)

**日本語の説明は [README.ja.md](README.ja.md) にあります。**

A fork of [kurogedelic/AcidZero](https://github.com/kurogedelic/AcidZero), the acid bass synth with a 16-step sequencer for the
M5Stack Cardputer Zero (320x170 LCD, Linux arm64). Many thanks to Leo Kuroshita for the original. This fork turns it into a small groovebox:

| | |
| --- | --- |
| ![Bass](docs/fork-303.png) | ![Drums](docs/fork-drums.png) |
| ![Lead 1](docs/fork-lead.png) | ![Lead 2, chords](docs/fork-lead2.png) |
| ![Patterns](docs/fork-patterns.png) | ![Song](docs/fork-song.png) |
| ![Files](docs/fork-files.png) | |

## What this fork adds

- **Drums**: 8 synthesised 909-style sounds x 16 steps, with accents and four ready-made beats
- **Two leads**: each with its own choice of 14 sounds (saw, strings, piano, distorted guitar ...), held notes, vibrato and a tempo-synced echo
- **Harmony**: lead 1 adds a second voice by itself, a 3rd, 5th, 6th or octave away, in the key of the song
- **Chords**: lead 2 plays three-note chords from one key: major, minor, 7th, minor 7, sus 4, dim, power
- **8 patterns (A-H)**, switched live: press one and it starts at the next bar
- **Mixer**: levels for bass, drums and both leads
- **Swing**: 50 to 75 %, saved with each song
- **Song mode**: a list of up to 32 patterns
- **Files**: save and load songs by name; the current work is also saved by itself
- **Headphone sound**: chosen automatically when headphones are plugged in (deeper kick, stereo)
- **Keys**: notes laid out like a piano, tempo and octave without the sym layer, long holds on the knob keys, system volume on fn+S / fn+D

All of it together uses about 21 % of one core on the device.

## Install

Download the `.deb` from [Releases](https://github.com/vrtest1/AcidZero/releases), copy it to the Cardputer Zero and run

```sh
sudo dpkg -i acidzero_*_arm64.deb
```

"AcidZero" appears in the launcher after a restart. It replaces the original AcidZero if that is installed; `sudo dpkg -r acidzero` removes it.
Built for and tried on a Cardputer Zero Lite with Debian 13 (trixie).

## Keys

**Tab** goes round the instruments: bass > drums > lead 1 > lead 2. **Space** plays and stops. Hold **Esc** to quit. **fn+S / fn+D**: volume. **fn+F / fn+X**: tempo.

### Bass and leads

| Keys | Does |
| --- | --- |
| `A`-`L` and `W E T Y U O P` | notes, like a piano (`A` = C) |
| `Z` / `C` | previous / next step |
| `Enter` | ADV: move on after each note |
| `N` / `M` | octave down / up |
| `V`, `X` | rest, accent |
| `B` | bass: slide; lead: hold the note before |
| `1`-`0` | the five knobs, two keys each |
| `Q` | bass: saw / square; lead: next sound (`Backspace`: previous) |
| `R` | patterns |
| `I` | bass: settings (MIDI, output); lead 1: harmony, lead 2: chord, for this step and the next notes |

### Drums

| Keys | Does |
| --- | --- |
| `1`-`8` | choose a drum: BD SD CP CH OH LT HT CY |
| `Q`-`I`, `A`-`K` | the 16 steps: off > hit > accent |
| `X` | next ready-made beat |
| `9` / `0` | drum level |
| `Backspace`, `Z` | clear this drum, undo |
| `B` / `N` / `M` / `L` / `O` | mute this drum / bass / drums / lead 1 / lead 2 |
| `P` | patterns |

### Patterns and songs

| Keys | Does |
| --- | --- |
| `A`-`H` | LIVE: start this pattern at the next bar; SONG: add it to the song |
| `Tab` | LIVE / SONG |
| `X` / `V` | LIVE: copy / paste a pattern |
| `Backspace`, `Z` | LIVE: clear a pattern, undo a clear or paste |
| `Z` / `X`, `Backspace` | SONG: move, delete |
| `J` / `K` | SONG: choose the pattern to edit |
| `Enter` | edit |
| `N` / `M` / `L` / `O` | mute bass / drums / lead 1 / lead 2 |
| `U` / `I` | the key of the song, for the harmony |
| `W` | mixer: `1`-`8` set the levels of bass, drums, lead 1, lead 2, `9` / `0` the swing; `W` again: back to the bass knobs |
| `S` | files |
| `R` | back |

Files are kept in `~/.config/acidzero/songs`.

## Build

```sh
./scripts/fetch_open303.sh
```

Then, on a Mac with [zig](https://ziglang.org/), `tools/build_mac.sh FOLDER` cross-builds without Docker; the script says what the folder must hold.
The original Docker build (`tools/build_arm64.sh`) is still here but has not been tried with these changes.
The desktop build (`src/main_sdl.cpp`) does not know the new keys yet.

## License

MIT, see [LICENSE](LICENSE); AcidZero is by Leo Kuroshita ([@kurogedelic](https://github.com/kurogedelic)). The sound engine of the bass is Open303 (MIT, Robin Schmidt), fetched at build time.
Other notices are in [NOTICE](NOTICE).
