# Configuration and use

## 1. Starting the game: the launcher

Players start **`nrlauncher`** (Windows: `nrlauncher.exe`; Linux menu: "NR
Engine"). The launcher is the only place where settings are changed:

| Tab | Settings |
|---|---|
| General | disc image, window/full screen, window size, frame rate, FPS counter, game language (translation mods), launcher language, memory cards |
| Graphics | renderer (OpenGL, Direct3D 9/10/11/12 on Windows, software), VSync, internal resolution, anti-aliasing, colour depth, dithering, texture filtering, scaling, aspect ratio, PGXP, widescreen — see [GRAPHICS.md](GRAPHICS.md) |
| Effects | post-processing, strength, tone mapping, brightness, contrast, saturation, gamma, with a live preview |
| Controls | device, bindings and port 2 for each player — see [CONTROLLERS.md](CONTROLLERS.md) |
| Audio | 3D sound (speakers / headphones), ray tracing, engine (own / Steam Audio), output rate, speakers, upmix, interpolation, reverb levels ([AUDIO.md](AUDIO.md)) |
| Advanced | native routines, GPU timing model, emulated CPU speed, physics step, renderer threads, log detail, disc check, folders, the first three mods found in `mods/` (asset packs, cheats) |

**Play!** saves the settings to `nrengine.ini` and starts the engine
(`nrengine`), then the launcher waits; when the game closes, the launcher comes
back (and shows the error, if the engine stopped with one).

The engine window **cannot be started on its own**: the launcher passes it a
one-time session token. Opening `nrengine` directly starts the launcher
instead. While the game runs there are no settings menus; the only keys are:

| Key | Action |
|---|---|
| **Esc** | pauses the game and shows *"Do you want to close the Engine?"*. **Yes** (selected by default, marked with an arrow) closes the engine; **No** resumes. Arrow keys / D-pad choose, Enter / ✕ confirm, Esc again = No |
| **F11** | toggle full screen |
| **F12** | PNG screenshot (in `screenshots/` in the data folder, `screenshot_NNN.png`; an existing file is never replaced) |

The launcher language (English US by default; English UK/Canada, Portuguese
Brazil/Portugal, Spanish Spain/Mexico/Latin America/Argentina/US, Chinese
Simplified China/Singapore, Chinese Traditional Taiwan/Hong Kong/Macau,
Japanese, Korean) changes only the launcher's own texts. The game's texts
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
4. any `.cue`/`.bin`/`.iso`/`.img` in `gamedata/` whose `SYSTEM.CNF` boots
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
| `mods.load` | — | other folders of `mods/`, comma separated (the launcher's Advanced tab switches them) |
| `mods.dump_assets` | — | folder where the textures and sounds the game uses are written ([MODS.md](MODS.md#asset-packs)) |
| `audio.spatial`, `audio.raytracing`, `audio.engine`, `audio.output_rate`, `audio.channels`, `audio.upmix`, `audio.interpolation`, `audio.game_reverb`, `audio.reverb`, `audio.thread` | see [AUDIO.md](AUDIO.md) | 3D sound, ray tracing and output quality (launcher: Audio tab) |
| `memcard.slot1` | `memcard1.mcd` | memory card in slot 1 (empty = no card) |
| `memcard.slot2` | — | memory card in slot 2 |
| `video.renderer` | `auto` | `auto`, `opengl`, `d3d12`, `d3d11`, `d3d10`, `d3d9`, `software` |
| `video.scale` | 3 | initial window size (320×240 × N) |
| `video.fullscreen` | 0 | 1 = full screen |
| `video.fps` | `original` | `original`, `20`, `30`, `60` |
| `video.show_fps` | 0 | 1 = frame-rate counter |
| `video.internal_resolution` … `video.widescreen` | — | picture enhancements: see [GRAPHICS.md](GRAPHICS.md) |
| `video.scaling = fsr1`, `video.fsr1_sharpness` | `bilinear`, `0.2` | AMD FSR 1.0 window scaling (OpenGL, Direct3D 10/11/12; builds with `NR_FSR`): see [GRAPHICS.md](GRAPHICS.md#amd-fsr-10) |
| `video.anisotropy` | `1` | anisotropic filtering 2/4/8/16 on the GPU renderers, with `video.texture_filter` 1 or 2: see [GRAPHICS.md](GRAPHICS.md#anisotropic-filtering) |
| `video.cas`, `video.cas_sharpness` | `0`, `0.5` | AMD FidelityFX CAS (OpenGL, Direct3D 9/10/11/12; builds with `NR_CAS`): see [GRAPHICS.md](GRAPHICS.md#amd-fidelityfx-cas) |
| `video.msaa` | `1` | MSAA 2/4/8 on the GPU renderers: see [GRAPHICS.md](GRAPHICS.md#anti-aliasing-ssaa-and-msaa) |
| `video.fxaa` | `0` | FXAA on the picture (every renderer): see [GRAPHICS.md](GRAPHICS.md#anti-aliasing-ssaa-and-msaa) |
| `video.upscaler`, `video.upscale_mode`, `video.frame_gen`, `video.dlss_model` | `off`, `quality`, `off`, `transformer` | DLSS / FSR 2 / FSR 3 / FSR 4 (prepared, not active yet): see [GRAPHICS.md](GRAPHICS.md#temporal-upscalers-dlss-fsr-2-fsr-3-fsr-4-prepared-not-active-yet) |
| `input.<button>` | see [CONTROLLERS.md](CONTROLLERS.md) | player 1 key (SDL key name) |
| `input2.<button>` | — | player 2 keys |
| `input.port2` | 0 | 1 = a controller is plugged into port 2 (2 players) |
| `pad1.device`, `pad2.device` | `auto` | `auto`, `none`, `sdl:...`, `hid:...` |
| `pad1.<button>`, `pad2.<button>` | — | controller bindings (empty = default) |
| `pad1.left_stick_dpad` | 1 | left stick also moves the D-pad |
| `engine.native_overrides` | 1 | 0 = run only the original code |
| `engine.native_trials` | 0 | 1 = also run the experimental native race routines (alpha: problems are expected); the call, decline and stepped counts are logged on exit. Needs `engine.native_overrides = 1`. The race profiler ignores it |
| `engine.gpu_timing_model` | 1 | 0 = instant GPU (diagnostics; changes the game's pace) |
| `engine.cpu_overclock` | 0 | emulated CPU multiplier (0 = automatic: 1, or 3–4 in the 60 fps mode) |
| `engine.physics_step` | `auto` | `auto`, `original`, `30`, `60` — see section 5 |
| `engine.threads` | 0 | software renderer threads (0 = automatic) |
| `debug.log_level` | 2 | 0 error, 1 warning, 2 info, 3 debug, 4 trace |
| `debug.log_file` | — | log file; the launcher always writes the engine log to `nrengine.log` in the settings folder |
| `launcher.language` | `en-US` | launcher language (BCP 47 code) |

Buttons: `up`, `down`, `left`, `right`, `cross`, `circle`, `square`,
`triangle`, `l1`, `r1`, `l2`, `r2`, `start`, `select`. Comments start with `;`
or `#`.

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
nrengine_headless [options] [disc image .cue/.bin/.iso]
```

| Option | Description |
|---|---|
| `--config FILE` | configuration file (default: `nrengine.ini` in the user folder) |
| `--memcard1 FILE`, `--memcard2 FILE` | memory cards (`""` = none) |
| `--pad2` | controller in port 2 |
| `--gamedata DIR`, `--list-discs` | `gamedata` folder / list the images found |
| `--language NAME`, `--mod LIST` | language and other mods ([MODS.md](MODS.md)) |
| `--dump-assets DIR` | write the textures and sounds the game uses to DIR, named for an asset pack ([MODS.md](MODS.md#asset-packs)) |
| `--telemetry N` | headless: log the player's speed, lap and race position (single-player races), the camera and the placed voices every N frames ([RAM_MAP.md](RAM_MAP.md)) |
| `--audio KEY=VALUE` | an `[audio]` setting ([AUDIO.md](AUDIO.md)), e.g. `--audio spatial=headphones` |
| `--gte-log A,B`, `--voice-log A,B` | diagnostics: every perspective transform of frames A and B, the sounding SPU voices of frames A to B (local analysis; outputs stay on your PC) |
| `--renderer R` | renderer name (headless always draws with the software renderer) |
| `--internal-res N`, `--aa N`, `--true-color`, `--no-dither`, `--filter N`, `--scaling M`, `--postfx M`, `--tonemap M`, `--pgxp`, `--widescreen` | picture enhancements |
| `--cas S`, `--fsr-sharpness S` | AMD CAS strength (0 = off) and FSR 1.0 sharpening, with `--scaling fsr1` (GPU renderers in a window; ignored by the headless runner) |
| `--scene KEY=VALUE` | a `[scene]` setting, e.g. `preset=high`, `weather=rain` (GPU renderers) |
| `--msaa N`, `--fxaa` | MSAA (GPU renderers) and FXAA (every renderer); ignored by the headless runner |
| `--anisotropy N` | anisotropic filtering 2/4/8/16 with `--filter 1` or `2` (GPU renderers); ignored by the headless runner |
| `--upscaler U`, `--upscale-mode M`, `--frame-gen N`, `--dlss-model M` | prepared features (not active yet; ignored by the headless runner) |
| `--fps MODE` | `original`, `20`, `30`, `60` |
| `--overclock N`, `--physics-step S`, `--threads N` | emulated CPU, physics step, renderer threads |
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
the file order of lines on the same frame. Example (skips screens and
accelerates):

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
| `rt_reflections`, `rt_shadows`, `rt_light` | 0/1: rays traced by the graphics card (OpenGL, Direct3D 10–12) |
| `rt_quality` | `low`, `medium`, `high` |
| `rt_dxr` | 0/1 (default 1): on Direct3D 12, rays by the ray tracing units of the card where it has them (DXR 1.1); the same picture (within 7 of 255 steps, 2026-12-28), less work |
| `depth_buffer` | 0/1: the 3D drawn with a depth per pixel; the next five turn it on by themselves |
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
