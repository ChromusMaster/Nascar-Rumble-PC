<div align="center">

# NR Engine — NASCAR Rumble Reimplementation Engine

**A from-scratch C99 engine that runs NASCAR Rumble (PlayStation, 2000) natively on Windows and Linux, from your own copy of the game.**

![Version](https://img.shields.io/badge/version-0.0.6--alpha-orange)
![Stage](https://img.shields.io/badge/stage-alpha-red)
![Platforms](https://img.shields.io/badge/platforms-Windows%207--11%20%7C%20Linux-blue)
![Language](https://img.shields.io/badge/language-C99-lightgrey)
![License](https://img.shields.io/badge/license-MIT-green)
[![Security and regression](https://github.com/ChromusMaster/Nascar-Rumble-PC/actions/workflows/security.yml/badge.svg)](https://github.com/ChromusMaster/Nascar-Rumble-PC/actions/workflows/security.yml)

</div>

---

> [!IMPORTANT]
> This repository contains **no game data**: no executable, no disc image, no
> textures, sounds, videos or text from the game, and **no PlayStation BIOS**
> (the engine needs none). You need your own legal copy of
> **NASCAR Rumble (USA, SLUS-01068)**. See [docs/LEGAL.md](docs/LEGAL.md).

> [!WARNING]
> **Alpha software (0.0.6-alpha).** Every game mode reaches its end, but
> behaviour can still differ from the console. Full compatibility is not
> claimed. Read [Current status](#current-status) before reporting a problem.

## Contents

- [What is this?](#what-is-this)
- [Current status](#current-status)
- [Why is there still a MIPS interpreter?](#why-is-there-still-a-mips-interpreter)
- [Repository layout](#repository-layout)
- [Requirements](#requirements)
- [Building and running](#building-and-running)
- [How it works](#how-it-works)
- [Reporting problems](#reporting-problems)
- [Documentation](#documentation)
- [Credits and license](#credits-and-license)

## What is this?

NR Engine runs the original program of NASCAR Rumble (the `SLUS_010.68`
executable read from *your* disc) on a PlayStation core written from
scratch, and replaces game routines with native C code that is checked bit
for bit against the original. Picture enhancements act only on what is
shown: the console VRAM the game reads stays identical to the hardware's,
and the test suite verifies it.

| Layer | Implementation |
|---|---|
| CPU | interpreted MIPS R3000A with delay slots, COP0 exceptions, instruction-cache and memory timing |
| GTE | bit-exact against 1 150 hardware test vectors |
| GPU | software rasteriser with a drawing-time model; render command list for the enhanced renderers |
| SPU | 24 voices, ADSR, reverb (with the console's resampling filters), CD audio input |
| CD-ROM | data reads, CD-DA playback, XA-ADPCM, multi-track CUE sheets |
| MDEC, DMA, timers, pads, memory cards | reimplemented from public documentation |
| Kernel | high-level reimplementation (HLE): **no Sony BIOS used or needed** |
| Native routines | the game's BS video decoder and the native race routines, verifiable with `--verify-natives` |

| Program | Purpose |
|---|---|
| `nrlauncher` | settings, disc selection, starts the game |
| `nrengine` | the engine window (started by the launcher) |
| `nrengine_headless` | the same engine without a window, for tests and diagnostics |
| `nrtool` | inspects your own image (identification, file CRCs, listing, disassembly, translation template) |
| `nrtests` and `nr_*` | unit and regression tests |

<p align="center">
  <img src="docs/images/launcher-general.png" width="49%" alt="Launcher, General tab: disc detected and ready">
  <img src="docs/images/launcher-tips.png" width="49%" alt="Launcher: the explanation of an option and of each of its choices">
  <img src="docs/images/launcher-graphics.png" width="49%" alt="Launcher, Graphics tab: renderer, internal resolution, SSAA, MSAA and FXAA">
  <img src="docs/images/launcher-scene.png" width="49%" alt="Launcher, Scene tab: quality level, shadows, reflections, weather, lens effects">
  <img src="docs/images/launcher-scene-3d.png" width="49%" alt="Launcher, second page of the Scene tab: depth buffer, curved models and track, marks, ray tracing">
  <img src="docs/images/launcher-audio.png" width="49%" alt="Launcher, Audio tab: 3D audio, ray tracing, output rate">
  <img src="docs/images/launcher-controls.png" width="49%" alt="Launcher, Controls tab: keyboard and controller buttons">
</p>

The pictures show the project's own launcher; captures of the game are
deliberately not part of the repository.

## Current status

The playable engine still uses a MIPS interpreter. With the native race
routines on (`engine.native_trials`), handwritten C99 and instruction-level
models built from the user's own disc (the repository holds no translation
of the game's code) cut the interpreted instructions by
**92.0%** from boot through the start of a single-player race, with **zero**
refused native calls and frames identical to the standard engine. See the
[measurements and limits](docs/STATUS.md#native-race-checkpoint).

| Milestone | Status |
|---|:---:|
| Boot without a BIOS (HLE kernel), legal screen, logos, intro video with audio in sync | ✅ |
| Menus, car and track selection, loading screens | ✅ |
| 3D race with AI cars, HUD, music and sound effects | ✅ |
| How the game works inside, documented identifier by identifier: vehicles, tracks and their scripts, narrator, cups, saves, texts ([Documentation](#documentation)) | ✅ |
| Memory card saving and loading | ✅ |
| Steady physics step (handling independent of frame drops) | ✅ |
| Collisions, ground and springs worked out twice as often, off by default ([CONFIG.md](docs/CONFIG.md#5-physics-step-handling-and-collisions)) | ✅ measured; whole races by hand pending |
| Renderers: Vulkan and OpenGL 3.3 (Windows, Linux), Direct3D 9/10/11/12, software; up to 8× resolution, 16× supersampling | ✅ |
| Quality of life, off by default: the complete truck (number 3) that the original keeps on the disc and never shows, and the narrator's lines that a mistake of the original keeps silent ([CONFIG.md](docs/CONFIG.md#4-nrengineini)) | ✅ whole races by hand pending |
| Keyboard and generic USB controllers (system driver or direct HID), remapping; DualShock with analog steering and vibration, or digital ([CONTROLLERS.md](docs/CONTROLLERS.md)) | ✅ with a virtual controller; a real one by hand pending |
| CD-DA and XA-ADPCM (not used by this game; synthetic tests only) | ✅ |
| CHD disc images (MAME format, version 5: LZMA, deflate and FLAC CD codecs), read with the engine's own code | ✅ |
| Mods: asset packs (textures, models, sound effects, music and speech, with a dump to start from), cheats, telemetry (F10) | ✅ |
| 3D sound: the game's sounds placed around the camera (speakers, 5.1/7.1, headphones with HRTF; in split screen around each player's own camera), ray tracing on the track mesh (occlusion, echoes, reverb; surface materials from the track's textures), 48/96 kHz output; own engine or Valve's Steam Audio ([AUDIO.md](docs/AUDIO.md)) | ✅ |
| Limit of the processor and of the graphics card (25, 50, 75% or none), for less heat; an explanation of every option and choice in the launcher | ✅ |
| Crash and error reports that say where to report | ✅ |
| PGXP (sub-pixel vertices, perspective-correct textures) and widescreen 16:9 (wider view, HUD in proportion, menus at 4:3) | ✅ |
| Upscalers on Direct3D 12 and Vulkan: NVIDIA DLSS (GeForce RTX), AMD FSR 2 and 3 (any card), FSR 4 (Radeon RX 6000 to 9000). NVIDIA's and AMD's libraries are not included: **you supply the file** ([how](docs/CONFIG.md#dlss-and-fsr-the-file-you-supply)). Developed and tested with DLSS 310.9.16, FSR 2.3.4 and 3.1.6 on a GeForce RTX 3060 | ✅ FSR 4 not tested; no frame generation |
| HUD drawn apart from the 3D with an upscaler, FSR 1.0 or CAS, so it stays sharp and clean (GPU renderers) | ✅ |
| Texture filters: bilinear, and smooth outlines of this engine's own design for textures, letters, HUD and menus; films without the marks of their compression; Lanczos scaling; a television effect in linear light ([GRAPHICS.md](docs/GRAPHICS.md#texture-filters), [compared with DuckStation](docs/GRAPHICS.md#compared-with-duckstation)) | ✅ |
| Anti-aliasing: SSAA up to 16× (every renderer), MSAA 2x/4x/8x (GPU renderers), FXAA (every renderer) | ✅ |
| AMD FSR 1.0 window scaling (any GPU; OpenGL, Vulkan, Direct3D 10–12) and AMD FidelityFX CAS sharpening (OpenGL, Vulkan, Direct3D 9–12), in builds made with AMD's code ([BUILD.md](docs/BUILD.md#amd-fidelityfx-fsr-10-and-cas)) | ✅ |
| Anisotropic filtering up to 16x and dynamic resolution (GPU renderers) | ✅ |
| Scene effects (GPU renderers, off by default): ambient occlusion and bounced light, sun shadows, reflections, highlights by surface, fog and light shafts, clouds, rain and snow, TAA/TSR/SMAA, motion blur, depth of field, bloom and lens effects, `.hdr` sky, `.cube` colour tables; the HUD stays sharp over them ([GRAPHICS.md](docs/GRAPHICS.md#scene-effects)) | ✅ pictures of the 21 tracks checked; whole races by eye pending |
| The 3D built again while the game runs (GPU renderers, off by default): depth buffer, curved cars and track, relief, draw distance, grass, tyre marks, smoke, fire and the tornado in their place, behind what stands before them; reflection probe and ray tracing on any card (OpenGL, Vulkan, Direct3D 10–12), by its ray tracing units on Direct3D 12 and Vulkan; models of your own ([GRAPHICS.md](docs/GRAPHICS.md#the-3d-built-again), [MODS.md](docs/MODS.md#asset-packs)) | ✅ pictures of the 21 tracks checked; whole races by eye pending |
| The same race as on another emulator with the console's BIOS, step by step and byte by byte: the 21 tracks, Time Trial, split screen, a DualShock, a whole championship, the music ([how to repeat it](docs/TESTS.md#against-another-emulator-ref_comparepy)) | ✅ |
| Every game mode to its end: results, points, trophies, everything that is unlocked, the nine hidden vehicles, the 21 tracks ([table](#game-modes)) | ✅ by program; whole races by hand in a window pending |
| `.deb` installed on a clean Debian 13 and Ubuntu 26.04, started and removed ([results](docs/TESTS.md#linux)) | ✅ in containers |
| Physical controllers ([the test by hand](docs/CONTROLLERS.md#the-test-by-hand)), Windows 7/8/11, Linux on a real graphics card | ⏳ |
| GPU renderers honouring the console mask bit (pixel-identical to the software renderer at 1×; the game itself never turns it on) | ✅ |
| PGXP and widescreen on the GPU renderers in a window: race on every GPU renderer, selection screens on Direct3D 12 | ✅ |

Last verification (2027-01-02, branch `claude-features-v9`, Windows, GCC
16.2 + SDL3, warnings as errors): every program builds, all 14 test programs
pass, and the game suite with the reference disc (7,335 checks; 9,321 with
`NR_TEST_GEOMETRY=1`, last run on 2027-01-01) reproduces the golden VRAM checksums (`boot400=9B2E1255`,
`race5600=6FA475B2`, `race2p_early5600=EB4EC43C`, `race2p_late5600=B35925F2`)
and those of the results, points, unlocks and records of 70 races ended, with the
native routines and without them, and gives the same values on Debian 13 and
Ubuntu 26.04. Step by step the races are those of the reference emulator
([TESTS.md](docs/TESTS.md#against-another-emulator-ref_comparepy)). The GPU renderers
were compared on all 21 tracks the same day, and with each other on 2026-12-30 in 20 scenes, Vulkan and ray tracing by the card
included, and in 8 with DLSS, FSR 2 and FSR 3, without a failure (numbers in
[GRAPHICS.md](docs/GRAPHICS.md#validation-2026-12-30)). Each tool keeps to a
quarter of the processor and of the graphics card
([TESTS.md](docs/TESTS.md#measured-2026-12-28)).
The complete list of differences
and pending work is in [docs/STATUS.md](docs/STATUS.md); the history is in
[CHANGELOG.md](CHANGELOG.md).

### Game modes

Played on the engine from the menus to the end and back (2026-12-31); how, and
what stays open, is in [docs/STATUS.md](docs/STATUS.md#game-modes).

| Mode | Status |
|---|---|
| Single Race: 21 tracks, Kid Play to Elite, alone or with a Cyber Driver | ✅ |
| Championship in Rookie: six cups from an empty profile, each opens what it should, the last one Pro | ✅ |
| Championship in Pro and in Elite: six cups each, Elite and the Grand Champion's video opened | ✅ |
| Legend championships: Rookie, Pro and Elite | ✅ |
| Wild Card Cup, EA Cup (EA Sports Car), Fast Track | ✅ |
| Teams: Cyber Driver, two players as a team, two teams | ✅ |
| Time Trial, Showdown | ✅ |
| Two players: Single Race, championship, Time Trial, Showdown; a race of four laps driven whole on the split screen | ✅ |
| The nine hidden vehicles: picked up on their tracks, kept on the memory card | ✅ |
| Compared with another emulator, step by step: 21 tracks, a championship, two players | ✅ |
| Showcase (four videos), Hall of Champs, password | ✅ |
| Memory card: the game asks to save what was won (with No chosen, as in the original) and loads it by itself when switched on | ✅ |
| Any of them by a person in a window, whole races | ⏳ |
| Compared with a real console | ⏳ |

✅ means that a program played it with the controller: some races driven whole,
in most of them the racers put at the last metres of the last lap. The game's
own code does the rest. `nrtests` repeats the main ones on every run, results,
points and unlocks included.

### Platforms

| Platform | Status |
|---|---|
| Windows 10 (x86-64) | built with MinGW-w64 GCC and SDL3; boot to race verified; every renderer starts |
| Windows 7 SP1 / 8.x / 11 | supported by the code (Windows 7 API level); not tested on real hardware |
| Linux (x86-64) | GCC and Clang, SDL3 or SDL2; the whole test suite with the disc gives the values of Windows, OpenGL and Vulkan draw the same (Mesa without a graphics card, 2027-01-01); a real graphics card not tried yet |
| Debian 13 / Ubuntu 26.04 | one `.deb` for both: installed on clean systems (containers), the game started from the launcher with OpenGL and Vulkan, removed without a trace |
| macOS | not supported |

## Why is there still a MIPS interpreter?

1. **The law.** Translating, decompiling or recompiling the game's
   executable produces a work derived from the game's code. So the
   repository never holds the game's code, its disassembly or any
   translation of it ([docs/LEGAL.md](docs/LEGAL.md)); two files that were
   register-level translations were removed on 2026-12-22.
2. **What is already native.** Routines rewritten from what they do (never
   from their instructions) and checked bit for bit against the original,
   plus instruction-level models that decode the user's own disc at run
   time. With them, a single-player race needs 92.0 % fewer interpreted
   instructions from boot to the start of the race, with zero refused calls
   and identical frames ([measurements](docs/STATUS.md#native-race-checkpoint)).
3. **What is left, and why.** Rare routines, device routines (CD, pads,
   timers, sound) and code the game loads from the disc while it runs. A
   routine is replaced only when it is proven to behave exactly like the
   original; until then the interpreter runs it, and it stays as the safety
   net for anything not yet covered.
4. **The way forward.** Cover the rest routine by routine, with input scripts
   that reach every mode, until 100 %. A recompilation generated on the
   user's PC from the user's own disc (like the local, private race map
   already used for profiling) would stay in the build folder and never be
   committed; whether to do it is the user's decision.

## Repository layout

```
CMakeLists.txt          # build: core library, programs, tests, packaging
memory.md               # rules and context for LLM assistants (AGENTS.md, CLAUDE.md point here)
CHANGELOG.md            # version history
src/
  psx/                  # PlayStation core: CPU, GTE, GPU, SPU, MDEC, CD-ROM, DMA, timers, SIO, HLE kernel
  native/               # native reimplementations of game routines
  render/               # render command list, software renderer, PGXP, post-processing
  platform/             # SDL frontend, OpenGL, Vulkan and Direct3D backends, system information
  launcher/             # nrlauncher, localisation, embedded font
  app/                  # options, game start, frame loop, headless runner, game state in RAM, audio output
  audio/                # 3D sound: placement, head model, ray tracing on the track, optional Steam Audio
  disc/                 # disc images (CUE/BIN, ISO, CHD), ISO9660, game identification, disc selection
  formats/              # game file formats (CTRL, SWVR, LSC, BS, texture pages, track mesh)
  mods/                 # translations, file replacement, asset packs, cheats
  input/                # controllers, HID parser
  common/               # files, configuration, paths, processes, crash reports
  tools/nrtool.c        # disc inspection tool
tests/                  # unit and regression tests (game tests need your disc)
scripts/                # build, packaging and package-check scripts
packaging/              # icons, .desktop entry, udev rule, Debian postinst
mods/Language/          # example translation (project-written text only)
docs/                   # documentation (English)
```

## Requirements

- Windows 7 SP1 or newer (x86-64), or Linux (x86-64).
- A C99 compiler (MinGW-w64 GCC, Clang or MSVC), CMake 3.16+, and the SDL3
  (or SDL2 ≥ 2.0.18) development package for the launcher and the window.
- Your own disc image of **NASCAR Rumble (USA)** (`.cue` + `.bin`, `.bin`,
  `.iso` or `.chd`). Nothing else: no BIOS.

## Building and running

**1. Install the tools.** Windows, with [MSYS2](https://www.msys2.org/) (UCRT64):

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-sdl3 mingw-w64-ucrt-x86_64-vulkan-headers
```

Debian/Ubuntu: `sudo apt install build-essential cmake libsdl3-dev libvulkan-dev`.

**2. Build.** Development builds treat warnings as errors:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DNR_WERROR=ON
cmake --build build
ctest --test-dir build
```

`scripts/build.sh` (Linux/MSYS2) and `scripts\build_windows.bat C:\SDL3`
(MinGW or Visual Studio with an SDL SDK) do the same. User and package builds
leave `NR_WERROR` off, so a newer compiler cannot stop the build.

**3. Add your disc.** Put the image in `gamedata/` next to `nrlauncher`, or
choose it with **Browse...** in the launcher.

**4. Run.** Start `nrlauncher`, adjust the settings and press **Play!**

Default keys: arrows = D-pad, Z = ✕, X = ◯, A = ▢, S = △, Q/W/E/R =
L1/R1/L2/R2, Enter = Start, Space = Select, Esc = pause/quit, F11 = full
screen, F12 = screenshot (local, personal use). Controllers:
[docs/CONTROLLERS.md](docs/CONTROLLERS.md).

**Debian/Ubuntu package:** `scripts/build_deb.sh` (or
`scripts\build_deb_docker.bat` on Windows with Docker) writes
`dist/nrengine_0.0.6~alpha_<arch>.deb`; install it with
`sudo apt install ./dist/nrengine_*.deb` and run `nrlauncher`.

**Game tests:** `NR_DISC=<your .cue> build/nrtests` adds the regression tests
with your disc (about 13 minutes, within a quarter of the processor). Everything else, including the CMake
options, is in [docs/BUILD.md](docs/BUILD.md) and [docs/TESTS.md](docs/TESTS.md).

## How it works

```mermaid
flowchart LR
    disc[("Your disc image<br/>(.cue/.bin/.iso/.chd)")] --> core
    subgraph core["nrcore (C99, no dependencies)"]
        cpu["R3000A CPU<br/>+ GTE (COP2)"]
        hle["HLE kernel<br/>(no BIOS)"]
        hw["GPU · SPU · MDEC<br/>CD-ROM · DMA · timers · pads"]
        native["Native C routines<br/>(verified bit-exact)"]
        cpu <--> hle
        cpu <--> hw
        cpu <--> native
    end
    core --> rlist["Render command list"]
    rlist --> render["Renderers<br/>D3D9/10/11/12 · Vulkan · OpenGL · software"]
    core --> audio["Audio output<br/>(console stereo, or 3D sound<br/>with ray tracing)"]
    audio --> sdl["SDL audio"]
    launcher["nrlauncher<br/>(settings)"] --> engine["nrengine<br/>(window)"]
    engine --> core
```

Details: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and
[docs/NATIVE.md](docs/NATIVE.md).

## Reporting problems

When a program crashes it writes `<program>-crash-<date>.txt` in the settings
folder (launcher → Advanced → **Open settings folder**), and when errors were
logged `nrengine.log` ends with a short summary. Both name the address to
report to: the issues page of the repository the program was built from (a
build from a fork points to that fork).

Open a new issue there with:

- the crash report and `nrengine.log`;
- the version shown at the bottom of the launcher, your system, CPU, GPU and
  the renderer selected;
- the steps that lead to the problem.

Do **not** attach disc images, files from the disc, memory cards, save
states, RAM/VRAM dumps, BIOS files or game screenshots beyond what shows the
problem.

## Documentation

- [docs/BUILD.md](docs/BUILD.md) — dependencies, building on Windows and Linux, CMake options, `.deb`
- [docs/CONFIG.md](docs/CONFIG.md) — launcher, disc selection, file locations, `nrengine.ini`, command line
- [docs/GRAPHICS.md](docs/GRAPHICS.md) — renderers, resolution, anti-aliasing, effects, scene effects, tone curves, frame rate
- [docs/CONTROLLERS.md](docs/CONTROLLERS.md) — keyboard, controllers, remapping, Linux udev rule
- [docs/MODS.md](docs/MODS.md) and [docs/TRANSLATIONS.md](docs/TRANSLATIONS.md) — `mods/` folder, language packs, file replacement, asset packs, cheats
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — modules, layers, execution flow
- [docs/NATIVE.md](docs/NATIVE.md) — native routines and how they are verified
- [docs/AUDIO.md](docs/AUDIO.md) — output quality, 3D sound and ray-traced acoustics
- [docs/FORMATS.md](docs/FORMATS.md) — disc images (CHD) and game file formats documented so far
- How the game works inside, identifier by identifier: 
  1) [docs/VEHICLES.md](docs/VEHICLES.md) (the 56 vehicles, their files and handling)
  2) [docs/TRACKS.md](docs/TRACKS.md) (tracks, kinds of race, track scripts)
  3) [docs/SPEECH.md](docs/SPEECH.md) (the narrator's events and clips)
  4) [docs/TROPHIES.md](docs/TROPHIES.md) (cups, trophies, what opens what)
  5) [docs/SAVES.md](docs/SAVES.md) (memory card and password)
  6) [docs/TEXTS.md](docs/TEXTS.md) (texts and screens)
  7) [docs/TEXTURES.md](docs/TEXTURES.md) (every texture: page, region, place in video memory, what it shows)
- [docs/RAM_MAP.md](docs/RAM_MAP.md) — the game's data in RAM used for telemetry, tests and cheats
- [docs/CODE.md](docs/CODE.md) — reference of public functions and types
- [docs/STATUS.md](docs/STATUS.md) — what is implemented and validated, differences, pending work
- [docs/TESTS.md](docs/TESTS.md) — automated tests and diagnostics
- [docs/LEGAL.md](docs/LEGAL.md) — what is never distributed and why
- [CHANGELOG.md](CHANGELOG.md) — version history
- [memory.md](memory.md) — project rules for contributors and LLM assistants
- [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) — third-party code and references

## Credits and license

- **psx-spx** (Martin Korth / nocash and contributors) — PlayStation hardware documentation.
- **ps1-tests** by Jakub Czekański — hardware test vectors.
- **OpenBIOS** from PCSX-Redux — reference for the memory-card event sequence.
- **SDL** — windowing, input and audio (zlib licence).
- **stb_truetype** by Sean Barrett — launcher text rendering (public domain / MIT).
- REDRIVER2, the Silent Hill PC port and PS2Recomp were consulted for how
  reimplementation projects are organised; no code from them is used.

### Acknowledgements

Ideas taken from other projects, implemented here with this project's own
code (no code was copied, so a later change of their licences does not affect
this repository):

- **[RecompOne](https://github.com/BlackLabelHQ/RecompOne)** (BlackLabelHQ) —
  asset packs that replace textures and sounds by a hash of what the game
  hands to the hardware, and a CHD reader that served as a reference for the
  engine's own one.
- **[nascar-rumble-modsdk](https://github.com/andreigor17/nascar-rumble-modsdk)**
  (andreigor17) — notes on the game's texture pages, track centre line, car
  roster and RAM map, each checked again on this engine
  ([FORMATS.md](docs/FORMATS.md), [RAM_MAP.md](docs/RAM_MAP.md)).
- **[DuckStation](https://github.com/stenzek/duckstation)** (Connor McLaughlin) —
  the reference the engine is compared with step by step, over its GDB server
  (`scripts/ref_compare.py`), and the yardstick for its picture
  (`scripts/picture_compare.py`). It is not part of this repository.
- **MAME** — the CHD format; `chdman` was used to make test images.
- **[Steam Audio](https://github.com/ValveSoftware/steam-audio)** (Valve,
  Apache-2.0) — optional second engine of the 3D sound, loaded at run time;
  its SDK is not part of this repository.
- **FXAA** (Timothy Lottes, NVIDIA) — the method of the FXAA option,
  written here from its published description (`src/render/fxaa.c`).

NR Engine is an unofficial fan project, not affiliated with, sponsored or
endorsed by Electronic Arts, NASCAR or Sony Interactive Entertainment.
NASCAR, NASCAR Rumble, EA SPORTS and PlayStation are trademarks of their
respective owners. No game content and no BIOS are distributed.

The project's own code, the NREngine Sans font and the icons are released
under the [MIT licence](LICENSE); third-party components are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
