# Configuration and use

## 1. Starting the game: the launcher

Players start **`nrlauncher`** (Windows: `nrlauncher.exe`; Linux menu: "NR
Engine"). The launcher is the only place where settings are changed:

| Tab | Settings |
|---|---|
| General | disc image, window/full screen, window size, frame rate, FPS counter, game language (translation mods), launcher language, memory cards, limits of the processor and of the graphics card |
| Graphics | renderer (OpenGL, Vulkan, Direct3D 9/10/11/12 on Windows, software), VSync, internal resolution, anti-aliasing (SSAA, MSAA, FXAA), colour depth, dithering, texture filtering, anisotropic filtering, scaling, FSR 1.0 sharpness, upscaler (DLSS, FSR 2/3/4) and its mode, aspect ratio, PGXP, widescreen — see [GRAPHICS.md](GRAPHICS.md) |
| Effects | post-processing, strength, tone mapping, CAS sharpening, brightness, contrast, saturation, gamma, with a live preview |
| Scene | scene effects of the GPU renderers on two pages: quality level, shadows, occlusion, reflections, fog, sky and weather, lens effects; the 3D built again, ray tracing ([below](#scene-scene-effects-gpu-renderers)) |
| Audio | 3D sound (speakers / headphones), ray tracing, engine (own / Steam Audio), output rate, speakers, upmix, interpolation, reverb levels ([AUDIO.md](AUDIO.md)) |
| Controls | device, bindings and port 2 for each player — see [CONTROLLERS.md](CONTROLLERS.md) |
| Advanced | native routines, GPU timing model, emulated CPU speed, renderer threads, log detail, disc check, physics step, collision checks, the lost truck and the narrator's lost lines, folders, the first three mods found in `mods/` (asset packs, cheats) |

**Play!** saves the settings to `nrengine.ini` and starts the engine
(`nrengine`), then the launcher waits; when the game closes, the launcher comes
back (and shows the error, if the engine stopped with one).

The engine window **cannot be started on its own**: the launcher passes it a
one-time session token. Opening `nrengine` directly starts the launcher
instead. While the game runs there are no settings menus; the only keys are:

| Key | Action |
|---|---|
| **Esc** | pauses the game and shows *"Do you want to close the Engine?"*. **No** resumes; **Yes** (selected by default, marked with an arrow) asks whether to save the state of the game: save and close, save and keep playing, close without saving, back to the game ([below](#save-states)). Arrow keys / D-pad choose, Enter / ✕ confirm, Esc again = back to the game; the mouse works too |
| **F11** | toggle full screen |
| **F12** | PNG screenshot (in `screenshots/` in the data folder, `screenshot_NNN.png`; an existing file is never replaced) |

### Save states

A save state keeps the whole console at one moment, like the save states of an
emulator: the next start goes on at the same place of the same race.

- **Saving.** Esc, then Yes, then *Save state and close* or *Save state and keep
  playing*. Left and right choose one of eight slots; the dialog shows the picture
  and the date of what is in it.
- **Closing the window** (the X, Alt+F4) saves the state by itself, when none was
  saved since the program started. *Close without saving* saves none. The automatic
  state before the last one is kept too.
- **Opening.** When there is a state, the engine asks at the start whether to open
  the last one; left and right go to the others. With *No* the game starts as always
  and every state stays.

The files are in `savestates/` of the data folder (`SLUS-01068_1.nrs` to `_8.nrs`,
`_auto.nrs`, `_auto_before.nrs`), 3.8 MB each; delete them there. They hold the
game's memory: never share them.

**A save state does not replace the memory card.** It holds no card: what the game
wrote to the card stays there, whatever state is opened, and only the game's own
save survives a new version of the engine that keeps its states in another way
(such states are not offered any more, and the log says so). Two things to know: a
state brings back the profile the game had in memory at that moment, so saving
inside the game afterwards writes that older profile to the card; and a state
belongs to the disc, and best to the translation and mods, it was made with: opened
with another translation, its menus keep their old language until the game loads
them again.

The launcher language (English US by default; English UK/Canada, Portuguese
Brazil/Portugal, Spanish Spain/Mexico/Latin America/Argentina/US, Chinese
Simplified China/Singapore, Chinese Traditional Taiwan/Hong Kong/Macau,
Japanese, Korean) changes the launcher's own texts and the dialogs of the engine's window. The game's texts
change only through a translation in `mods/Language` ([MODS.md](MODS.md)).
Chinese, Japanese and Korean need a system font with those characters
(Windows has them; on Linux install `fonts-noto-cjk`).

## 2. The disc image

The engine reads **your** image of the NASCAR Rumble disc (USA, SLUS-01068)
directly. Accepted formats:

| Format | Notes |
|---|---|
| `.cue` + `.bin` (MODE2/2352) | recommended (1:1 copy of the disc). One or several `FILE` entries, `AUDIO` tracks, `INDEX 00/01` and `PREGAP` are understood; track 1 must be the data track. Relative `FILE` names are next to the CUE, absolute ones are used as they are |
| `.bin` alone (2352 bytes/sector) | detected by size/sync pattern |
| `.iso` (2048 bytes/sector) | accepted; sector headers are synthesised |
| `.chd` (MAME, version 5) | accepted; compressed with LZMA, deflate or FLAC ([FORMATS.md](FORMATS.md#chd-version-5-v)) |

Nothing is extracted to your computer: files are read from the image while
the game runs.

At start-up the image is identified:

- the ISO9660 file system and `SYSTEM.CNF` are read;
- the SHA-1 of the executable `SLUS_010.68` is compared with the reference
  `2726ac3e6f3d756f78982f7c66e507fc3aaf7aff`;
- names and sizes of the 108 files on the disc are checked (the "Check every
  disc file at start" option also checks the CRC32 of each one).

| Situation | Result |
|---|---|
| path does not exist | `File not found: ...` |
| not a CD image / too small | an error that explains why |
| another PlayStation game | refused: it is not NASCAR Rumble |
| NASCAR Rumble with different files (other region, modified) | refused; `--allow-modified` (headless) runs it anyway at your own risk (native routines are enabled only if the original code matches) |

The launcher shows the result in its status line. To check an image without
running the game:

```sh
nrtool info   "NASCAR Rumble (USA).cue"
nrtool verify "NASCAR Rumble (USA).cue"
```

### Where the image is looked for

As in the Silent Hill PC port: a **`gamedata/`** folder where you put your own
image, detected automatically. Order:

1. the image chosen in the launcher (`game.disc`, full path);
2. `game.disc_image`: a file name inside `gamedata/`;
3. the expected names `NASCAR Rumble (USA).cue` / `.bin` inside `gamedata/`;
4. any `.cue`/`.bin`/`.iso`/`.img`/`.chd` in `gamedata/` whose `SYSTEM.CNF` boots
   `SLUS_010.68` — identified by **content**, the file name does not matter.

`gamedata/` is searched in the data folder (section 3), next to the
executables and in the current folder. The launcher lists everything it found
(with the reason an image was refused) and has a **Browse...** button.

## 3. Where files are kept

| Mode | When | Settings (`nrengine.ini`) | Memory cards, screenshots, logs, `gamedata/`, `mods/` |
|---|---|---|---|
| portable | the executables' folder is writable and not under `/usr`, `/opt` or (Windows) `Program Files` (a zip extracted anywhere, a build folder) | next to the executables | next to the executables |
| installed (Linux) | `.deb` or `cmake --install` | `~/.config/nrengine/` (`$XDG_CONFIG_HOME`) | `~/.local/share/nrengine/` (`$XDG_DATA_HOME`); example mods also from `/usr/share/nrengine/mods` |
| installed (Windows) | executables under Program Files (even when run as administrator) or in another read-only folder | `%APPDATA%\NREngine` | `%APPDATA%\NREngine` |

The launcher's Advanced tab shows the folders in use and opens them.

Every option of the launcher explains itself: rest the pointer on it (or reach
it with the keyboard or the controller) and a box says what it is for and what
each of its choices does; an open list explains the item that is lit.

## 4. `nrengine.ini`

Written by the launcher; a commented template is in `nrengine.ini.example`.
Unknown keys and comments are kept when the launcher saves. Keys:

| Section.key | Default | Description |
|---|---|---|
| `game.disc` | — | image path |
| `game.disc_image` | — | image name inside `gamedata/` |
| `game.gamedata` | — | another `gamedata` folder |
| `game.language` | — | language folder in `mods/Language` ([MODS.md](MODS.md)) |
| `game.verify` | 0 | 1 = check the CRC32 of every disc file at start |
| `game.lost_truck` | `off` | the complete truck, Jay Sauter's number 3, that the original has on the disc and never shows: `2`, `6`, `16`, `24`, `52` or `86` = the number of the truck whose place it takes, in the menus and in races ([VEHICLES.md](VEHICLES.md#model-35-the-lost-truck-number-3-e)). Saves work with and without it: the vehicle keeps its place in the list |
| `game.lost_lines` | 0 | 1 = the narrator says the lines for being hit again by the same car, which a mistake in the original keeps silent ([SPEECH.md](SPEECH.md#events)) |
| `mods.load` | — | other folders of `mods/`, comma separated (the launcher's Advanced tab switches them) |
| `mods.dump_assets` | — | folder where the textures and sounds the game uses are written ([MODS.md](MODS.md#asset-packs)) |
| `audio.spatial`, `audio.raytracing`, `audio.engine`, `audio.output_rate`, `audio.channels`, `audio.upmix`, `audio.interpolation`, `audio.game_reverb`, `audio.reverb`, `audio.thread` | see [AUDIO.md](AUDIO.md) | 3D sound, ray tracing and output quality (launcher: Audio tab) |
| `memcard.slot1` | `memcard1.mcd` | memory card in slot 1 (empty = no card) |
| `memcard.slot2` | — | memory card in slot 2 |
| `video.renderer` | `auto` | `auto`, `opengl`, `vulkan`, `d3d12`, `d3d11`, `d3d10`, `d3d9`, `software` |
| `video.scale` | 3 | initial window size (320×240 × N) |
| `video.fullscreen` | 0 | 1 = full screen |
| `video.fps` | `original` | `original`, `20`, `30`, `60` |
| `video.show_fps` | 0 | 1 = frame-rate counter |
| `video.draw_thread` | 1 | the picture is drawn on a processor thread of its own while the next one is emulated (Vulkan, Direct3D 10/11/12); 0 = one after the other, as up to 0.0.6-alpha of 2027-01-01. See [GRAPHICS.md](GRAPHICS.md#drawing-while-the-game-runs) |
| `video.internal_resolution` … `video.widescreen` | — | picture enhancements: see [GRAPHICS.md](GRAPHICS.md) |
| `video.scaling = fsr1`, `video.fsr1_sharpness` | `bilinear`, `0.2` | AMD FSR 1.0 window scaling (OpenGL, Vulkan, Direct3D 10/11/12; builds with `NR_FSR`): see [GRAPHICS.md](GRAPHICS.md#amd-fsr-10) |
| `video.texture_filter`, `video.sprite_filter` | `nearest` | textures of the 3D, and the 2D (letters, HUD, menus): `nearest` (console), `bilinear`, `edges` (smooth outlines): see [GRAPHICS.md](GRAPHICS.md#texture-filters) |
| `video.film_smoothing` | `0` | 1 = films without the marks of their compression: see [GRAPHICS.md](GRAPHICS.md#films) |
| `video.anisotropy` | `1` | anisotropic filtering 2/4/8/16 on the GPU renderers, with `video.texture_filter` `bilinear` or `edges`: see [GRAPHICS.md](GRAPHICS.md#anisotropic-filtering) |
| `video.cas`, `video.cas_sharpness` | `0`, `0.5` | AMD FidelityFX CAS (OpenGL, Vulkan, Direct3D 9/10/11/12; builds with `NR_CAS`): see [GRAPHICS.md](GRAPHICS.md#amd-fidelityfx-cas) |
| `video.msaa` | `1` | MSAA 2/4/8 on the GPU renderers: see [GRAPHICS.md](GRAPHICS.md#anti-aliasing-ssaa-and-msaa) |
| `video.fxaa` | `0` | FXAA on the picture (every renderer): see [GRAPHICS.md](GRAPHICS.md#anti-aliasing-ssaa-and-msaa) |
| `video.upscaler` | `off` | `dlss`, `fsr2`, `fsr3`, `fsr4`: NVIDIA DLSS and AMD FSR on the Direct3D 12 and Vulkan renderers; the library is yours to supply, see [below](#dlss-and-fsr-the-file-you-supply) and [GRAPHICS.md](GRAPHICS.md#temporal-upscalers-dlss-fsr-2-fsr-3-fsr-4) |
| `video.upscale_mode` | `quality` | `native` (edges only; not with `fsr2`), `quality`, `balanced`, `performance`, `ultra_performance`: how small the 3D is drawn |
| `video.dlss_model` | `default` | the network DLSS uses: `default` (NVIDIA's choice), `k`, `l`, `m` |
| `video.frame_gen` | `off` | frame generation is not implemented; the key is kept and has no effect |
| `input.<button>` | see [CONTROLLERS.md](CONTROLLERS.md) | player 1 key (SDL key name) |
| `input2.<button>` | — | player 2 keys |
| `input.port2` | 0 | 1 = a controller is plugged into port 2 (2 players) |
| `pad1.device`, `pad2.device` | `auto` | `auto`, `none`, `sdl:...`, `hid:...` |
| `pad1.<button>`, `pad2.<button>` | — | controller bindings (empty = default) |
| `pad1.type`, `pad2.type` | `auto` | what the game finds in the port: `dualshock` (sticks and vibration), `digital`, or `auto`: a DualShock when the controller has two sticks ([CONTROLLERS.md](CONTROLLERS.md#dualshock-or-digital)) |
| `pad1.left_stick_dpad` | 1 | left stick also moves the D-pad (digital controller only; a DualShock steers with it) |
| `engine.native_overrides` | 1 | 0 = run only the original code |
| `engine.native_trials` | 0 | 1 = also run the experimental native race routines (alpha: problems are expected); the call, decline and stepped counts are logged on exit. Needs `engine.native_overrides = 1`. The race profiler ignores it |
| `engine.gpu_timing_model` | 1 | 0 = instant GPU (diagnostics; changes the game's pace) |
| `engine.cpu_overclock` | 0 | emulated CPU multiplier (0 = automatic: 1, or 3–4 in the 60 fps mode) |
| `engine.physics_step` | `auto` | `auto`, `original`, `30`, `60` — see section 5 |
| `engine.physics_parts` | `original` | `original`, `fine`: how often springs, walls and contact between cars are worked out — see section 5 |
| `engine.threads` | 0 | software renderer threads (0 = automatic) |
| `engine.cpu_limit` | 0 | most of the processor the game may use: `25`, `50`, `75` percent of its logical processors, `0` = no limit |
| `engine.gpu_limit` | 0 | most of what the graphics card can do that the game may use: `25`, `50`, `75`, `0` = no limit; see [GRAPHICS.md](GRAPHICS.md#limit-of-the-graphics-card) |
| `debug.log_level` | 2 | 0 error, 1 warning, 2 info, 3 debug, 4 trace |
| `debug.log_file` | — | log file; the launcher always writes the engine log to `nrengine.log` in the settings folder |
| `launcher.language` | `en-US` | launcher language (BCP 47 code) |

Buttons: `up`, `down`, `left`, `right`, `cross`, `circle`, `square`,
`triangle`, `l1`, `r1`, `l2`, `r2`, `start`, `select`. Comments start with `;`
or `#`.

### DLSS and FSR: the file you supply

NR Engine carries no NVIDIA or AMD file. To use DLSS or FSR 2/3/4:

1. use the Direct3D 12 or the Vulkan renderer (launcher, or
   `video.renderer = d3d12` or `vulkan`); on Linux Vulkan, which has DLSS only;
2. get the file from its maker and accept its licence:
   - DLSS (GeForce RTX): `nvngx_dlss.dll`, from
     [NVIDIA's DLSS SDK](https://github.com/NVIDIA/DLSS), folder
     `lib/Windows_x86_64/rel` (Linux: `libnvidia-ngx-dlss.so.<version>`, folder
     `lib/Linux_x86_64/rel`);
   - FSR 2, 3 and 4: `amd_fidelityfx_upscaler_dx12.dll` for Direct3D 12 or
     `amd_fidelityfx_upscaler_vk.dll` for Vulkan, from
     [AMD's FSR SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)
     2.x, folder `Kits/FidelityFX/signedbin`;
3. put it in the folder of `nrengine.exe`;
4. choose the upscaler in the launcher (Graphics) or in `nrengine.ini`.

Take these files from their makers only, never from a site that collects
DLLs; Windows shows the signature of NVIDIA or AMD in the file's properties.
Without the file the game says so and runs without the upscaler. Developed
and tested with DLSS 310.9.16 and the FSR SDK 2.4.0 on a GeForce RTX 3060 with
Windows, on both renderers; DLSS on Linux was never run, and FSR 4 could not be tested, because that card does not run it
([results](GRAPHICS.md#validation-2026-12-28-1)).

## 5. Physics step (handling and collisions)

NASCAR Rumble measures how long each game frame took (in 1/300 s ticks),
averages the last four frames and moves the cars, the camera and the collision
tests by that amount. On the console the frame time keeps changing (from about
1/60 s to 1/30 s or longer, depending on how much is on screen), and the
original simulation is not fully independent of that step: the same input
produced different speeds when only the frame timing changed (measured from
one race snapshot, see [STATUS.md](STATUS.md)). Longer steps also let the
collision probes move further between two tests, which matches the reported
symptoms (cars feeling heavier or lighter at certain points, colliding with
something that is not visibly there, or falling where there is still road).

`engine.physics_step` makes the step constant:

| Value | Behaviour |
|---|---|
| `auto` (default) | 30 Hz steps; 60 Hz steps in the 60 fps mode |
| `30` | every game frame lasts exactly 1/30 s (two video fields). The game can still show fewer frames when the scene is heavy; it then slows down slightly instead of taking a longer step |
| `60` | every game frame lasts 1/60 s. Needs `video.fps = 60` (the engine raises the emulated CPU to 4× for it); otherwise 30 is used |
| `original` | the console behaviour (variable step) |

With a constant step, a race replayed from the same snapshot with the
emulated CPU at 1×, 2× and 4× gives pixel-identical pictures — the handling no
longer depends on the frame rate. The game's code and data are not changed:
the engine waits inside the game's own frame-timing loop (the same way the
game's replay mode already does) and hands the game a fixed step. It is an
enhancement: choose `original` for console-exact timing.

`engine.physics_parts` (launcher: Advanced, "Collision checks") says how the
cars move within a step:

| Value | Behaviour |
|---|---|
| `original` (default) | in one piece (steps of 1/19 s and longer in two), and walls, ground and other cars are looked at once, where the car ends up |
| `fine` | in parts of at most 1/60 s, with everything looked at in every part |
| `2` to `15` | the longest part in ticks of 1/300 s (`fine` is 5); shorter parts cost more |

With `fine` the cars bounce off walls closer to what very short parts give
([measured](NATIVE.md#the-cars-2026-12-28)), and the handling changes a little,
as it does between the 30 and the 60 Hz step. The emulated processor needs up
to a tenth more time, so with `engine.cpu_overclock = 0` and a steady step it
runs at 2×; at 1× busy moments slow down.

The game's replays are the recorded controls driven again: watch one with the
choice it was recorded with.

## 6. Memory cards

128 KB raw images (`.mcd`/`.mcr`, the format used by other emulators). A
missing file is created and formatted. Saves are written to the file at once.
An existing file is never overwritten unless it was read as a valid card: a
file of another size (for example a card with a header from another tool) is
renamed to `<name>.bak` and a new formatted card is used; a file that cannot be
read leaves the slot empty and is not touched.

## 7. Command line (diagnostics)

The window engine takes no user options (the launcher writes everything to
`nrengine.ini`). Started without the launcher it logs that its command line is
ignored and opens the launcher; an invalid command line shows a message box.
`nrengine_headless` runs the same engine without a window and accepts the
settings as options, for tests and bug reports (numbers are kept in range:
log level 0–4, scale 1–8, threads 0–64, overclock 0–8):

```
nrengine_headless [options] [disc image .cue/.bin/.iso/.chd]
```

| Option | Description |
|---|---|
| `--config FILE` | configuration file (default: `nrengine.ini` in the user folder) |
| `--memcard1 FILE`, `--memcard2 FILE` | memory cards (`""` = none) |
| `--pad2` | controller in port 2 |
| `--pad1-type TYPE`, `--pad2-type TYPE` | `auto`, `digital` or `dualshock` |
| `--gamedata DIR`, `--list-discs` | `gamedata` folder / list the images found |
| `--language NAME`, `--mod LIST` | language and other mods ([MODS.md](MODS.md)) |
| `--dump-assets DIR` | write the textures and sounds the game uses to DIR, named for an asset pack ([MODS.md](MODS.md#asset-packs)) |
| `--telemetry N` | headless: log the players' speed, lap and race position, the camera and the placed voices every N frames ([RAM_MAP.md](RAM_MAP.md)) |
| `--audio KEY=VALUE` | an `[audio]` setting ([AUDIO.md](AUDIO.md)), e.g. `--audio spatial=headphones` |
| `--gte-log A,B`, `--voice-log A,B` | diagnostics: every perspective transform of frames A and B, the sounding SPU voices of frames A to B (local analysis; outputs stay on your PC) |
| `--renderer R` | renderer name (headless always draws with the software renderer) |
| `--internal-res N`, `--aa N`, `--true-color`, `--no-dither`, `--filter F`, `--sprite-filter F`, `--film-smoothing`, `--scaling M`, `--postfx M`, `--tonemap M`, `--pgxp`, `--widescreen` | picture enhancements |
| `--cas S`, `--fsr-sharpness S` | AMD CAS strength (0 = off) and FSR 1.0 sharpening, with `--scaling fsr1` (GPU renderers in a window; ignored by the headless runner) |
| `--scene KEY=VALUE` | a `[scene]` setting, e.g. `preset=high`, `weather=rain` (GPU renderers) |
| `--msaa N`, `--fxaa` | MSAA (GPU renderers) and FXAA (every renderer); ignored by the headless runner |
| `--anisotropy N` | anisotropic filtering 2/4/8/16 with `--filter bilinear` or `edges` (GPU renderers); ignored by the headless runner |
| `--upscaler U`, `--upscale-mode M`, `--dlss-model M` | DLSS and FSR 2/3/4 (Direct3D 12, Vulkan; ignored by the headless runner) |
| `--scale N`, `--fullscreen` | size of the window and full screen; ignored by the headless runner |
| `--fps MODE` | `original`, `20`, `30`, `60` |
| `--lost-truck N`, `--lost-lines` | what the original left unused (`game.lost_truck`, `game.lost_lines`) |
| `--overclock N`, `--physics-step S`, `--physics-parts P`, `--threads N` | emulated CPU, physics step and its parts, renderer threads |
| `--cpu-limit N`, `--gpu-limit N` | limits of the game window: 25, 50, 75 or 0 |
| `--verify`, `--allow-modified` | disc checks |
| `--no-native`, `--verify-natives`, `--native-trials`, `--gpu-instant` | engine internals ([NATIVE.md](NATIVE.md)) |
| `--log-level N`, `--log-file FILE` | logging |
| `--frames N` | stop after N video frames |
| `--screenshot-every N`, `--screenshot-at A,B`, `--screenshot-dir DIR` | PNG captures |
| `--vram-at N`, `--ram-at A,B` | VRAM (PNG) / main RAM (binary) dumps |
| `--input-script FILE` | scripted input (below) |
| `--wav FILE` | write the SPU output (44.1 kHz stereo) |
| `--save-state-at N:FILE`, `--load-state FILE` | machine snapshots for local analysis (they contain game memory: never share them) |
| `--trace`, `--dump-hle`, `--peek ADDR`, `--watch-pc ADDR`, `--watch-write ADDR`, `--profile-pc A,B` | debugging |
| `--profile-race FILE`, `--profile-stock FILE`, `--strict-manual FILE` | headless only, must be the first option, needs `--input-script`: exact 5,600-frame instruction profile (TSV). `--profile-race` adds the native trials, `--profile-stock` keeps the standard overrides, `--strict-manual` halts (exit 3) on the first instruction without a native implementation. See [FORMATS.md](FORMATS.md) and `memory.md` ("Native progress reports") |

For a two-player profile, put the profiler first and connect port 2.

```text
nrengine_headless --profile-race build/re_analysis/pair2.tsv --pad2 --input-script two_players.txt DISC
```

Use a fresh output path and substitute your local script and disc paths.
The script must select two players in the menu. Keep its results separate
from the single-player baseline.

### Scripted input

Text, one line per change: `frame buttons`, where buttons is `none` or a
comma-separated list of
`select,start,up,right,down,left,l2,r2,l1,r1,triangle,circle,cross,square`.
For port 2 add `| buttons` (e.g. `100 cross | start`). The state holds until
the next line. Lines out of frame order are sorted (with a warning), keeping
the file order of lines on the same frame. With a DualShock in the port
(`--pad1-type dualshock`) `stick=X,Y` among the buttons puts its left stick
there: 0 to 255, 128 in the middle (e.g. `4700 cross,stick=40,128`). Example
(skips screens and accelerates):

```
3610 cross
3618 none
4700 cross
```

## 8. Logs and problem reports

| File (settings folder) | Contents |
|---|---|
| `nrengine.log` | log of the last game session; when errors were logged it ends with where to report them |
| `shaders/` | shaders already compiled for Direct3D, to start faster; may be deleted at any time |
| `nrengine.log.1` | log of the session before (the launcher keeps one) |
| `<program>-crash-<date>.txt` | written when a program crashes: version, commit, system, cause, last log lines, and the issues page to report to |

The issues page is the one of the repository the program was built from (a
fork reports to itself). Attach the report and the log; never attach game
files, disc images, memory cards, save states or a BIOS.

## `[scene]`: scene effects (GPU renderers)

`preset = off | low | medium | high | ultra` sets a level; the other keys
change one effect each. Values marked 0..1 are strengths.

| Key | Values |
|---|---|
| `ao`, `ao_strength` | `off`, `ssao`, `ssgi`; 0..1 |
| `shadows`, `shadow_strength` | `off`, `hard`, `soft`, `pcss`; 0..1 |
| `contact_shadows`, `baked_light`, `materials`, `reflections` | 0/1 |
| `reflection_probes` | 0/1: what surrounds the car, in its paint and glass |
| `rt_reflections`, `rt_shadows`, `rt_light` | 0/1: rays traced by the graphics card (OpenGL, Vulkan, Direct3D 10–12) |
| `rt_quality` | `low`, `medium`, `high` |
| `rt_dxr` | 0/1 (default 1): on Direct3D 12 and Vulkan, rays by the ray tracing units of the card where it has them (DXR 1.1, `VK_KHR_ray_query`); the same picture (within 7 of 255 steps, 2026-12-28), less work |
| `depth_buffer` | 0/1: the 3D drawn with a depth per pixel, so that smoke, fire and the tornado are behind what stands before them; the next five turn it on by themselves |
| `models` | `original`, `smooth`: curved cars and objects |
| `terrain` | `original`, `smooth`, `relief`: curved track; with bumps on rock, soil and grass |
| `draw_distance` | 0..1: also what the game leaves out, up to 1,500 m; 0 = the game's own |
| `grass` | 0..1 |
| `decals` | `off`, `marks` (tyres), `full` (and a worn road) |
| `fog`, `clouds` | 0..1 |
| `light_shafts`, `god_rays`, `auto_exposure` | 0/1 |
| `weather`, `weather_amount`, `weather_sound` | `clear`, `rain`, `snow`; 0..1; 0/1 |
| `sky`, `lut`, `lut_strength` | path of an `.hdr` panorama; of a `.cube` table; 0..1 |
| `sun_azimuth`, `sun_elevation` | `auto` or degrees |
| `bloom`, `lens_flare`, `lens_dirt`, `motion_blur`, `depth_of_field` | 0..1 |
| `chromatic_aberration`, `vignette`, `grain`, `heat_haze`, `camera_shake` | 0..1 |
| `taa`, `smaa` | `off`, `on`, `tsr`; 0/1 |
| `dynamic_resolution` | 0/1 |
