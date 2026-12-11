# AcidZero (fork with drums, leads, chords and songs)

**日本語の説明は [README.ja.md](README.ja.md) にあります。**

A fork of [kurogedelic/AcidZero](https://github.com/kurogedelic/AcidZero), the acid bass synth with a 16-step sequencer for the
M5Stack Cardputer Zero (320x170 LCD, Linux arm64). Many thanks to Leo Kuroshita for the original. This fork turns it into a small groovebox:

| | |
| --- | --- |
| ![Bass](docs/fork-303.png) | ![Drums](docs/fork-drums.png) |
| ![Lead 1](docs/fork-lead.png) | ![Lead 2, chords](docs/fork-lead2.png) |
| ![Patterns](docs/fork-patterns.png) | ![Song](docs/fork-song.png) |
| ![Files](docs/fork-files.png) | ![MIDI assignment](docs/fork-assign.png) |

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
- **Export**: the song as a standard MIDI file, for GarageBand, Logic and the like, or as a WAV file
- **MIDI pads and knobs**: give any pad or knob one of 141 functions; an Akai MPD218 works as soon as it is plugged in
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

**Tab** goes round the instruments: bass > drums > lead 1 > lead 2. **Space** plays and stops. **Esc** opens the pattern screen and goes back; hold it to quit. **fn+S / fn+D**: volume. **fn+F / fn+X**: tempo.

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

### Files

| Keys | Does |
| --- | --- |
| `F` / `X`, `Enter` | choose, load |
| `S`, `A` | save, save under another name |
| `N`, `U` | new song, undo a load or new |
| `M` | export as MIDI |
| `W` | export as WAV |
| `Backspace` | delete |
| `R` | back |

Songs are kept in `~/.config/acidzero/songs`, in a text format of this fork's own (`.acid`).
Exports go to `~/Music/AcidZero`, named after the song; an older export of the same name is replaced. In SONG mode that is the whole song, in LIVE mode four times the current pattern. What is muted is left out.

- **MIDI**: one track each for the bass, the drums and the two leads, with tempo, swing, accents, harmony and chords as notes. The sounds themselves are not in a MIDI file.
- **WAV**: what AcidZero plays, 16-bit stereo, the headphone mix. It is made in the background, in about a fifth of the song's length on the device.

## Akai MPD218

Plug it into the USB port. It is recognised by its name, and this layout works at once, for the MPD218 only; other MIDI devices keep the usual behaviour (notes, and six knobs by controller number).
The MPD218 must send what it sends as it leaves the factory: pads = notes 36-83 on channel 10, knobs = CC 3, 9, 12, 13, 14, 15.

**Knobs (bank A)**, from 1 to 6, are the knobs on the screen from the left. They never make the sound jump when you change screens.

| Screen | 1 | 2 | 3 | 4 | 5 | 6 |
| --- | --- | --- | --- | --- | --- | --- |
| Bass, drums, patterns | cutoff | reso | envmod | decay | accent | tempo |
| Leads | tone | length | vibrato | echo | level | tempo |
| Patterns, with the mixer | bass level | drum level | lead 1 level | lead 2 level | | tempo |

**Pads** (1 = bottom left, 16 = top right)

Pads 9-16 of banks A and C do the same on every screen:

| Pad | Does |
| --- | --- |
| 9 | play / stop |
| 10 | tap tempo |
| 11 | open the pattern screen, or go back |
| 12 | next instrument; on the pattern screen LIVE / SONG |
| 13-16 | mute bass, drums, lead 1, lead 2 |

Pads 1-8, and bank B:

| Bank | Bass and leads | Drums | Patterns |
| --- | --- | --- | --- |
| A, 1-8 | 8 notes, from C (they follow the octave) | the 8 drums | patterns A-H |
| B, 1-16 | move to step 1-16 (1 = top left) | set step 1-16 | - |
| C, 1-8 | patterns A-H | patterns A-H | play the instrument you came from |

Pads play sounds; they do not write into the pattern (bank B on the drum screen does). Bass notes from the pads are silent while the sequencer runs.
The mixer is on the `W` key of the pattern screen.

### Assign pads and knobs yourself

On the bass screen press `I`, choose PADS/KNOBS and press `Enter`. Then **hit a pad or turn a knob, choose what it does, and press `Enter`**.

| Keys | Does |
| --- | --- |
| `F` / `X` | move in the list (hold to scroll) |
| `Z` / `C` | previous / next group |
| `Enter` | assign |
| `Backspace` | clear this pad or knob |
| `M` | put the MPD218 layout back |
| `U` | undo |
| `Tab` | back |

Any MIDI device can be assigned this way. The list also holds the keys of the keyboard (KEYS).
Banks A and C change places on the pattern screen, so to change bank A there, hit the pad on **bank C** here; the screen says which one it is.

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
