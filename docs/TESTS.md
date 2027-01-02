# Tests and diagnostics

## Running

```sh
scripts/run_tests.sh                                    # unit tests only
scripts/run_tests.sh "/path/NASCAR Rumble (USA).cue"    # + tests with your disc
```

or directly `build/nrtests` (with the `NR_DISC` variable for the data tests),
or `ctest --test-dir build` (passes `NR_DISC` if it was set when `cmake` ran).
Development builds use `-DNR_WERROR=ON`; a warning is a failure.

### Within a quarter of the computer

Builds and tests must not take more than 25% of the processor, nor tests more
than 25% of the graphics card ([memory.md](../memory.md), "Load limit"), and
they do not need more:

| Tool | How it keeps to it | Why it is not slower |
|---|---|---|
| `nrtests` with `NR_DISC` | limits itself to a quarter of the processors, below normal priority (not on a CI machine; `NR_NO_LIMIT=1` turns it off) | the checks with the game's data are seventeen runs that do not depend on each other: they run side by side, each in a program of its own (`--serial`: one after another in one program). The longest one, drawn in software, uses all the processors allowed |
| `nr_render_check` | the same; a frame waits until it fits into the share of the card of the last second (`--gpu N`, default 20) | the game runs once and every renderer draws the same frames, only those that lead to the picture, from a snapshot |
| Direct3D renderers | — | compiled shaders are kept in `shaders/` in the settings folder, so only the first start compiles them |
| `python scripts/limit.py COMMAND` | for everything else: builds (`limit.py ninja -j 4 -C build`), `ctest`, and with `--gpu 25` programs that draw | — |

### Renderers against each other (`nr_render_check`)

```sh
NR_DISC=game.cue NR_TEST_CACHE=/private/folder nr_render_check tests/render_cases.txt [case...]
```

No window is shown. Each line of `tests/render_cases.txt` is a scene: input
script, frame, how many fields are drawn before it, renderers and the options
of `nrengine`. All of them draw the same fields; the check fails when more than
32 pixels (1 in 20,000) differ from the first renderer by more than the line
allows (8 of 255; the APIs round a few edges differently), when the
console's VRAM depends on what is drawn, or, with `--ref DIR`, when a picture
differs at all from the one another build wrote with `--save DIR`. The times
it prints are measured at the same clock of the card for all of them, so they
can be compared with each other. A renderer can carry settings of its own
(`d3d12+antialiasing=16`). The first run makes the snapshots in
`NR_TEST_CACHE`: they hold the game's memory, keep them private.

`tests/upscale_cases.txt` is the list for DLSS and FSR 2/3. It needs Windows,
a build with `NR_DLSS` and `NR_FFX` and the vendors' two libraries next to the
program; run it with small pictures (`--height 480`). An upscaled picture is
never the same as another one, so the limit there is a closeness in decibels:
the last picture against the same moment drawn at the full size with 16
samples per pixel ([results](GRAPHICS.md#validation-2026-12-28-1)).

### Texture packs

A case may load a pack (`--mod NAME`, a folder under `mods/` where the program
runs). It then starts from power-on, without snapshots: a texture is recognised
when the game uploads it. No case of this kind is in the repository, because a
pack that matches the game is made of the game's own pictures
(`--dump-assets`); make one on your computer and keep it there.

### Every track (`tests/track_cases.txt`)

The same program with a script `drive-L.T` in place of a file goes to a race on
track T of locale L by itself and drives along the road
(`tests/play.c`). `tests/track_cases.txt` holds two moments on each of the 21
tracks, with the effects and the 3D built again, rays included.

### Against another emulator (`ref_compare.py`)

The same race on this engine and on a reference emulator, step by step, and
every byte that decides how it goes on has to be the same:

```sh
python scripts/ref_compare.py --disc GAME.cue --emulator duckstation-qt-x64-ReleaseLTCG.exe --bios FOLDER [--trials] [case...]
```

Both machines are driven over the GDB remote protocol by the same commands:
this engine by `build/nr_gdb`, a program that answers it, and DuckStation by the
server it brings along. It is started with a data folder of its own, its
interpreter, its software renderer and **the BIOS of your console**; your
settings, saves and memory cards are not touched, and on Windows no window
appears. `--reference HOST:PORT` takes any other emulator that answers `g`, `m`,
`M`, `Z0` and `c`. Needed: Python 3.8, your disc, your BIOS, and the emulator,
which is not part of this project. `numpy` only for `audio`.

Two things are given to both, because two consoles would differ in them as
well: the seed of the game's random numbers, and the length of each step, which
the game measures with the console's timer (ten ticks of 1/300 s). The buttons
come from a small program that steers along the road.

| Case | What is compared | Result of 2027-01-01 |
|---|---|---|
| `code` | the game's program in the memory once the menus are up (632,160 bytes), the profile of a new game (7,295 bytes) | the same |
| `race` | Single Race, six cars, 1,400 steps (47 s): after **each** step the records of the six racers (speed, lap, place, damage, ...), up to 42 objects and the random numbers | the same, state `E330677E`; also with the native routines (`--trials`) |
| `timetrial` | alone on the track, 700 steps | the same, `14A77166` |
| `split` | two players, 700 steps | the same, `59D12652` |
| `dualshock` | a DualShock: what the game finds, 700 steps steered by turns with the stick and the D-pad, what it sends to the motors (on in 231 of the steps) | the same, `52EB1D40` |
| `tracks` | 300 steps on each of the **21 tracks** | the same on all of them |
| `cup` | the Gold Rush championship: places, times and best laps of three races, points 10/8/6/4/2/1 added up to 30/24/18/12/6/3, the screens on the way home, everything that is unlocked (`800B7135` to `800B7158`), the records of the track and of the cup | the same |
| `audio` | six seconds of the menu's music, both recordings laid over each other | correlation 0.9999, loudness × 1.000 |

On Fowl Play (`SE1`) the two load things to other addresses, by the time the
loading takes; there two addresses count as the same, and six bytes of new
objects that the game never sets are left out. The program says so when it does it.

What it found: the engine's own kernel had destroyed five instructions of the
game, in the code of its Controller screen ([CHANGELOG](../CHANGELOG.md));
`nrtests` looks at the whole program in the memory since. What it cannot tell:
whether the emulator is right where both agree, and how long things take (the
length of a step is given).

### The same pictures from another emulator (`picture_compare.py`)

For a comparison by eye ([GRAPHICS.md](GRAPHICS.md#compared-with-duckstation)).
Windows only:

```sh
python scripts/picture_compare.py scenes --disc GAME.cue --emulator duckstation-qt-....exe --bios FOLDER --out PRIVATE
python scripts/picture_compare.py shoot --disc ... --emulator ... --bios ... --out PRIVATE xbr GPU.Renderer=Vulkan GPU.ResolutionScale=4 GPU.TextureFilter=xBRBinAlpha
```

`scenes` brings both machines to the same step of a race on five tracks, as
`ref_compare.py` does, and to two menus, and keeps a save state of DuckStation and a
snapshot of this engine of each. `shoot` draws them in DuckStation with any of its settings.
This engine draws the snapshots with `nr_render_check`: put `NAME.nrs` into `NR_TEST_CACHE`
as `NAME_FRAME.nrs` (the frame is its first four bytes), name the case's script after it (a text file
with `0 cross` is enough), and use `--lead 0 --last 12 --save FOLDER`, which writes the last
twelve fields, one folder each. The files hold the game's memory and pictures: keep them private.

### Linux

`scripts/test_linux.sh` builds with warnings as errors, runs the unit tests,
and with `NR_DISC` the suite with the game's data and `nr_render_check`, which
leaves the Direct3D renderers out and compares OpenGL with Vulkan, Khronos'
validation layer on. `scripts/test_linux_docker.sh` does it in a container
(`debian:13`, or `NR_TEST_IMAGE=ubuntu:26.04`) with a quarter of the processors:

```sh
NR_DISC=/path/game.cue NR_TEST_CACHE=/private/folder scripts/test_linux_docker.sh
```

Without a graphics card Mesa draws with the processor, rays included
(lavapipe): slow, but the pictures count. Its two programs round the edge of a
texel differently a little more often, so 320 pixels may differ there instead of 32.

The package is tested as a player would use it:

```sh
scripts/build_deb_docker.sh                                  # dist/nrengine_..._amd64.deb, built on Debian 13
NR_DISC=/path/game.cue scripts/test_deb_docker.sh            # fresh debian:13 and ubuntu:26.04
```

It is installed with `apt` on a clean system, its files and libraries are
checked, an ordinary user starts the launcher on a screen without a monitor
(Xvfb) and clicks **Play!**, the game has to be up after half a minute with OpenGL and
with Vulkan, and after `apt purge` nothing may be left.

**Run on 2027-01-01** in containers of Debian 13 (GCC 14, SDL 3.2.10, Mesa 25.0.7)
and Ubuntu 26.04 (SDL 3.4.2, Mesa 26.2.4), x86-64, without a graphics card:

| What | Debian 13 | Ubuntu 26.04 |
|---|---|---|
| Build, warnings as errors, SDL3 | ok (also with SDL 2) | ok |
| CTest, 13 programs | 13/13 | 13/13 |
| The suite with the disc, seventeen runs | 7,007 ok, 0 failures, 21 minutes with two processors | 7,007 ok, 0 failures |
| The same with `NR_TEST_GEOMETRY=1`, before `controls` and `drive2p` were added | 9,054 ok, 0 failures | 9,054 ok, 0 failures |
| Reference values (pictures, results, unlocks, records) | those of Windows | those of Windows |
| OpenGL against Vulkan, 19 scenes of `tests/render_cases.txt` at 480 lines (two more have one renderer there; no FSR 1.0 and CAS in this build); Khronos' validation layer on | all within their limits, rays by ray queries too | the same |
| `.deb` built on Debian 13: `apt install`, files, libraries, start as an ordinary user | ok | ok |
| Launcher, **Play!**, the game in its window after half a minute | OpenGL and Vulkan | OpenGL and Vulkan |
| `apt purge` | nothing left | nothing left |
| A crash (`SIGSEGV` sent to the running game) | report written | not tried |

Not covered by this: a real graphics card with its driver, a desktop with Wayland or
X11, sound and controllers of real hardware, speed.

### Measured (2026-12-28)

Ryzen 7 5700X, GeForce RTX 3060, Windows 10, Release build, no window shown.
Peaks are of one second.

| Run | Time | Processor | Graphics card |
|---|---|---|---|
| `ctest`, 12 programs without the disc (GCC Release / Debug) | 5 s / 9 s | peak 7% | — |
| `nrtests` with the disc and `NR_TEST_GEOMETRY=1` | 500 s (about 16 minutes before) | average 19%, peak 25% | — |
| `nr_render_check`, 15 scenes, 63 pictures | 144 s (15 to 25 s per picture before, each in a window of its own) | within its quarter | average 6%, peak 16% |
| The same with `--fresh 1` | 148 s | within its quarter | average 5%, peak 19% |
| `nr_render_check`, 20 scenes with the HUD apart and Vulkan, one program per scene (`--gpu 10`, 720 lines) | 19 minutes | within its quarter | peak 13% |
| The same with `tests/upscale_cases.txt`, 8 scenes, Direct3D 12 and Vulkan (`--gpu 5`, 480 lines) | 10 minutes | within its quarter | peak 13% |
| 2026-12-30: `ctest` | 5 s | peak 6% | — |
| 2026-12-30: `nrtests` with the disc and `NR_TEST_GEOMETRY=1` | 512 s | within its quarter | — |
| 2026-12-31: `nrtests` with the disc, fourteen runs (with `NR_TEST_GEOMETRY=1`) | 800 to 890 s (703 s) | within its quarter | — |
| 2027-01-01: `nrtests` with the disc, seventeen runs (with `NR_TEST_GEOMETRY=1`) | 932 s (815 s) | within its quarter | — |
| 2027-01-01: `nr_render_check` with `tests/track_cases.txt`, 42 pictures by four renderers (`--gpu 15`, 480 lines), the snapshots made on the way | 22 minutes | within its quarter | average 5% |
| 2027-01-01: `ref_compare.py`, all cases but `tracks` / the 21 tracks | 6 minutes / 12 minutes | two to three processors | — |
| 2026-12-30: the 20 scenes, one program per scene (`--gpu 15`) | 8 minutes | within its quarter | average of the busiest scene 12% |
| 2026-12-30: the 8 scenes of the upscalers (`--gpu 15`) | 3 minutes | within its quarter | average of the busiest scene 8% |

The 500 s are those of the longest run, the race drawn in software at 2x with
16x anti-aliasing; the seven others end within the first 80 s. The scenes of
`nr_render_check` were run apart, with a second program that stops them should
the card pass 24% for a second; it did so twice, and those scenes were
run again.

The check of the instruction-level models failed once on that day: an
instruction with an odd offset (`lw v0,-15(s0)`) never met an aligned address
in 32 random trials. The test aims at one now, and keeps its random addresses
away from the device registers, where it could wait forever for the SPU.

The first runs found and fixed: `limit.py` took the folder `cmake/` for the
program `cmake`; one second of the card reached 26% when frames were long
(the pause after each frame was proportional; now the last second is
counted); and the baked light depended on how fast its thread was (145 pixels
by up to 2 of 255 between two runs of `ultra`), so the check waits for it
after every field. Since then the pictures repeat pixel for pixel, with the
renderers started again for every scene or kept.

| Test program (CTest name) | What it covers |
|---|---|
| `nrtests` (`unit`) | the groups below; the game group with `NR_DISC` |
| `nr_savestate_tests` (`savestate`) | save states: what comes back and what does not (the memory cards), the order of the slots, the automatic one and the one before, damaged files, another build, another disc; the dialogs: every answer by keys and mouse, every language in five window sizes |
| `nr_regressions` (`regressions`) | defects fixed in the audit: hostile CTRL/SWVR sizes, HID counts, config rewriting, memory-card backup, snapshot validation, audio drop, multi-track CUE, CD-DA playback, XA-ADPCM decoding, crash report contents; rules of the picture (GPU detection, DLSS/FSR 2/3/4 per GPU and renderer, the sizes they draw for a window, MSAA, anisotropic filtering); FSR 1.0 and CAS rules, embedded AMD sources (present only in builds with `NR_FSR`/`NR_CAS`), the choice of passes per frame and when the grading pass is neutral (`test_ffx`); MSAA allowed on the GPU renderers only; FXAA smooths a staircase edge and leaves flat areas and the console's dither alone (`test_fxaa`) |
| `nr_chd_tests` (`chd`) | CHD reader with `tests/data/chd_synth.chd` (synthetic: LZMA, FLAC, Mode 1 ECC, padding, stored pregap), deflate vectors (stored, fixed, dynamic, zlib), CRC-16, ECC, damaged and wrong-version files |
| `nr_audio3d_tests` (`audio3d`) | panning laws (stereo, 5.1, 7.1), the head model (ITD, head shadow), ray queries on a box and a wall (with the material of the triangle hit), surface materials from colours, the `TTEX` records and a region's mean colour, the `TSEG` decoder (synthetic chunk, bad index, truncated), the `[audio]` settings, the processing chain (a voice to the right is louder and earlier in the right ear; to the left on speakers it comes out of the left speaker), and split screen: the half of the room of each player, every voice relative to its own listener, a wall that hides the sound from one of them only |
| `nr_scene_tests` (`scene`) | scene effects without a GPU: the memory of each view (two players, a mirror each: no history is shared or begun again, one clock), settings and quality levels written and read back, damaged `.hdr` and `.cube` files, the shader sources of every API, the programs compiled for DXR and Vulkan against their sources, what a cut of the camera starts again, prizes in the console's order and smoke by its distance, batching of semi-transparent primitives (the same result as one by one), scenery told from the backdrop, baked light, weather sound, dynamic resolution, the limit of the graphics card against a simulated one |
| `nr_geometry_tests` (`geometry`) | the 3D built again, on a made-up track and model in RAM: the reader (damaged memory included), curved patches without cracks, the tree for the rays against every triangle, OBJ files (damaged ones included), pictures of the worn road, relief that grows without a jump, whole frames that leave RAM and VRAM untouched, what a prize puts on a car told from the car, the shield, the body of the tornado by night and by day, models without normals, the end of the backdrop, the camera of a replay, the wheels of a car far away, how far the drawn ground is from the flat one |
| `nr_render_check` (not in CTest: needs the disc and a graphics card) | the renderers against each other and against an earlier build ([below](#renderers-against-each-other-nr_render_check)) |
| `nr_asset_tests` (`assets`) | PNG write/read, WAV reading, SPU-ADPCM encoding, re-encoding of the streams of a synthetic `.AV`, sample hash, texture identification, dump and replacement (palette, any palette, GPU-drawn areas), named cheat values, lap and place of two players in two grids with the records in other places |
| `nr_config_security` | configuration fault injection and atomic replacement |
| `nr_font_security` | font bitmap sizes and allocation failures |
| `nr_mod_security` | translation catalog parsing and unsafe paths |
| `nr_render_security` | 40 renderer configurations, VRAM copies and uploads |
| `nr_atomic_io` (Linux) | five failure stages of the atomic write |
| `nr_drawer_tests` (`drawer`, with SDL) | the thread that draws, with a renderer that takes notes: 240 fields arrive in order, each with its own commands, place on the screen and overlay, also when drawing takes longer; the settings and renderers that take turns; what is left when it closes |
| `nr_sdl_tests` (`sdl_adapter`, with SDL) | SDL2/SDL3 adapter with the dummy drivers; a virtual controller: each of the 14 buttons gives its own and no other, the triggers, the left stick in six positions for a digital controller and for a DualShock, both motors |

Without `NR_DISC` the data group is reported as **skipped** — no game data is
needed for the unit tests. `scripts/build_deb.sh` runs the unit tests before
packaging.

## What is tested

### Unit tests (no game files)

| Group | Coverage |
|---|---|
| `cpu` | load delay slot, branch delay slot, unaligned LWL/LWR, DIV/DIVU edge cases, ADD overflow exception (EPC/CAUSE), disassembler |
| `gte` | RTPS (projection, SZ3, FLAG), division overflow, NCLIP, LZCS/LZCR, AVSZ3, IRGB/ORGB |
| `gpu` | quick fill, quad and triangle with the top-left fill rule, CPU→VRAM→CPU round trip, saturated semi-transparency |
| `dma` | OTC (ordering table) and completion after the modelled delay |
| `timers` | timer 2 with target, reset at target and IRQ |
| `picture filters` | `edges`: weights that add up, gradients as the bilinear filter, a diagonal that is straight and one pixel wide, upright edges, nothing sharpened where pixels are larger than texels, the same value on both sides of a texel's border; Lanczos without halos, larger and smaller; the light of the television effect; films: even pictures unchanged, small steps at blocks smoothed, large ones kept; the settings, the old numbers too |
| `controllers` | the controller port byte by byte: digital pad; DualShock with its configuration mode, which byte drives which motor, its light switched off by the game; an empty port; pulled out while it shakes |
| `bs` | BS v2 decoder (DC, AC, sign, end of block/frame) and a grey MDEC macroblock |
| `adpcm` | SPU-ADPCM blocks: shift, saturation, filter 1 |
| `disc` | synthetic 40-sector ISO: volume, file lookup, reads, synthesised sector header; identification without an executable; error messages (missing file, CUE pointing at a missing BIN, audio first track, unsupported track mode) |
| `misc` | CRC32, SHA-1, INI, PNG writing |
| `hle` | HLE kernel call from MIPS code (`strlen` through A0h) |
| `audio_sync` | dynamic rate control: queue at target → ratio 1; full queue → up to 0.5 % faster; overfull → block dropped; interpolation keeps a ramp |
| `swr` | recording the command list does not change console VRAM; replay at 1×/15-bit identical to the console rasteriser (whole VRAM); 4× + AA 16x: scale 16, exact interior colours, partial sample coverage on edges |
| `discsel/overlay` | image detection in `gamedata/` by content, precedence of choices; replacing a file with a larger one (virtual sectors) without changing the image file; INI update keeping comments and section headers |
| `hid` | HID report-descriptor parser and report decoding: "PC Twin Shock"-style pad (5 axes, hat, 12 buttons, vendor padding) and a game pad with report IDs |
| `session` | launcher session token: 32 hex digits, unique, accepted only when the command line and the environment match |
| `color` | sRGB round trip; every tone curve keeps black and white, is monotonic and neutral on greys, keeps the hue of saturated yellow and does not crush dark purple; colour grade keeps grey luminance, does not clip saturated yellow and cyan, and is the identity at strength 0 |
| `physics parts` | `engine.physics_parts`: values read, not enabled without the game's code, every step from 1 to 25 ticks handed out whole in parts no longer than asked |
| `launcher font` | the embedded font covers every text of the launcher in the languages with Latin letters; the explanations of a list have one part per choice in every language, none of them empty |
| `use limit` | `engine.cpu_limit` and `engine.gpu_limit`: 25, 50 and 75 accepted, anything else is no limit; read from the configuration file |
| `lost truck and lines` | `game.lost_truck` and `game.lost_lines`: values read, nothing enabled or written without the game's code; when a hit is "again by the same car" (contact that goes on, parted and back, too soon, forgotten, another car, too light, another race), never the line said last, silence while paused, speaking or in a hard crash |
| `pgxp` | precision cache hit/miss, one entry for the same vertex, several depths kept on one pixel and chosen per polygon, a corner shared with the polygon before, no mixture of two frames, 20 000 vertices without replacement, expiry after `NR_PGXP_MAX_AGE` flips |
| `pgxp cpu` | vertices the CPU derives: a corner next to a projected point, through words and through halves; no vertex out of a loop counter, out of two plain integers, or out of a copy older than `NR_PGXP_MAX_AGE` flips; halves that do not get out of step with one left alone; the corner of a puff on the pixels of other vertices has the distance of the puff |
| `widescreen view` | the lens calculation of the widescreen view tests and the camera observer, which changes nothing while the GTE is not narrowed |
| `pgxp frame` | one recorded frame: projected polygons precise, a rectangle at a projected position among the 3D narrowed around its centre (billboard), 2D after the 3D narrowed around the screen centre at the game's integer positions despite chance matches, a full-screen 2D frame shown at 4:3, a vblank of overlapping 2D pieces covering under half the screen kept at 16:9 (race results panel), a menu with a model at 4:3 with nothing narrowed, also when it takes two vblanks and two corners match by chance, and a fade over the 3D kept at 16:9 |
| `gfx budget` | memory budget → per-axis limit, render budget for GPU/software, `nr_gfx_fit` lowering AA first and then the internal resolution under a memory limit |

### With the user's data (`NR_DISC`)

| Test | Criterion |
|---|---|
| identification | status `OK`, sectors read from the CD |
| LSC screens | all 70 `.LSC` files decode with the native decoder |
| determinism | two runs of 400 frames → same VRAM CRC32 |
| the game's program | after the start its 632,160 bytes in RAM are the executable's: nothing of the engine's kernel may write there |
| native routines | 1 500 frames with `--verify-natives`: zero mismatches and at least one check per replaced routine |
| regression (boot) | VRAM CRC32 at frame 400 = reference |
| regression (race) | scripted input through the menus into the race with the accelerator pressed; VRAM CRC32 at frame 5 600 = reference; more than 100 000 primitives drawn; RAM map (`docs/RAM_MAP.md`): the player's car at `800C0B54`, 39 mph, first lap, race position 4 (the screen shows `4/6`), no player 2, six cars with one human, the camera at its recorded position with the view record's orientation, at least one voice placed in the world |
| regression (2 players) | two scripts choose "2 Players" and drive both controllers into split screen; they differ only in when the input starts; VRAM CRC32 at frame 5 600 = reference for each; more than 100 000 primitives drawn; each camera looks at its own player's car, and the placed voices are panned to the side of the player they are played for |
| native progress | only with `NR_TEST_GEOMETRY=1`: in the single-player race and both two-player races, interpreted instructions and refused native calls stay at or below the ceilings recorded in `tests/test_main.c` |
| memory card | Game Options > Load and Save > Save on a new card image: the image holds the `MC` header and the directory entry `BASLUS-01068` in use (0x51) |
| RAM reserved for mods | 0x6000–0xBFFF stays zero up to the race without mods (neither the game nor the HLE kernel uses it) |
| short parts of the cars' step | the scripted race with the steady step and `engine.physics_parts = fine`: two parts per step, the bodies tested in every one, the CPU at 2x, six cars in the race and at least four of them moving |
| lost truck and lines | the truck chosen in the menu and raced (roster record, block of the disc loaded), a rival put before the player every two seconds: one line of event 17 is said, not three |
| `drive` | a race of four laps driven to the end with the controller alone (`play_drive` steers towards the centre line): places, times and best laps that agree with each other, the clock of the race against the fields shown, the new records of the track, the main menu again |
| `drive2p` | the same race by two players on a split screen, each steered with its own controller to the finish: both among the results, places in the order of the times |
| `controls` | the same moment of a race again and again, one button each time, through the controller port: accelerate, brake, brake backwards, the other brake, left, right, power-up, back on the road, speedometer, camera (two buttons), mirror, horn (a voice that is silent otherwise), pause and on again; the stick half and whole to the left and to the right; the motors after a crash |
| `hidden` | the nine hidden vehicles: each on its track only in its class, picked up by driving through it, the bit at once, the vehicle and its screen after the race, on that track no more, and all nine on the memory card after switching on again |
| `cups` | the six championships of Rookie from an empty profile with a memory card in slot 1: what is closed cannot be chosen; three races each, points 10, 8, 6, 4, 2 and 1 added up race after race, the table in order; after every cup **exactly** what it opens (all 36 bytes of the progress), the record with its trophy, the game asks and saves, over the older save too; the file on the card (progress, records, both sums); the console switched on again: everything loaded, Pro and the EA Cup start; another console without a card: the password of the first gives the same progress. The Hall of Champs opens and closes |
| `classes` | the sixth cup of Pro (opens Elite) and of Elite (opens the Grand Champion's video; the four videos of the Showcase move and read from the disc), a Legend in Elite (counts for the lower classes), the Wild Card and the six races of the EA Cup (opens the EA Sports Car). The five cups before and what they open are written into the memory first |
| `modes` | one player: Single Race in Kid Play and Rookie, with a Cyber Driver, Time Trial, Showdown; a championship in second place (silver, opens nothing) and one with a Cyber Driver (gold as a team) |
| `modes2p` | two players: Single Race standard, as a team and with Cyber Drivers, Time Trial, Showdown; a championship as a team; one under the time of the Fast Track, which opens Pro at once |
| picture enhancements | the same race with 2× + AA 16x + 24-bit + bilinear + PGXP + CRT + ACES produces the same console VRAM |

The runs that play to the end (`tests/test_play.c`, with the player in
`tests/play.c`) wait for what the game shows, not for fixed frames. But for
`drive` and `drive2p`, they do not drive the laps: once the race runs, the racers are put one
after the other at the last metres of their last lap, and the clock is moved
(a total of three seconds would open the Fast Track). Those, and in `hidden` the place of the car before the vehicle, are the only values
written; crossing the line, places, times, points, records and what opens are the
game's own work. Each one also gives a CRC32 of all results on the way and of
the progress and records at the end, compared with a reference. It must be the
same with `NR_TEST_GEOMETRY=1`: a native routine that changes a time by a
hundredth of a second, or a point, fails. They also fail when the game asks for
something the engine does not have.

The data tests run with `engine.physics_step = original`, so the reference
values describe the console behaviour. References are in
`tests/golden_slus01068.txt` (CRC32 values only, no game data). When an
intended, validated change alters the output, update them with
`build/nrtests --update-golden` (with `NR_DISC` set) and record the reason in
`docs/STATUS.md`.

The native progress ceilings were measured on 2026-12-28, when the cars moved
to the instruction-level models, and match
[the native race checkpoint](STATUS.md#native-race-checkpoint). A change that
raises either count fails. When a validated conversion lowers them, lower the
ceilings in the same change.

Typical time: under a second without data; 14 to 16 minutes with data (six
5 600-frame races: two single-player, two two-player, one with the lost truck
and lines, one with enhanced rendering, by far the longest; and the seven runs
that end 70 races) within a quarter of the computer. Last result, on the
branch `claude-features-v8` (2027-01-01): 4,896 ok without the disc and 9,321 with it and
`NR_TEST_GEOMETRY=1`, zero failures, the older regression values unchanged (before the
picture filters 4,704, and 7,007 with the disc alone); CTest 12/12 (GCC Release on Windows), 13/13 on Debian 13 and Ubuntu 26.04,
there also with the sanitizers. Before that, on
`claude-features-v7` (2026-12-31): 4,645 ok without the disc, 6,784 with it
and 8,894 with `NR_TEST_GEOMETRY=1`, zero failures, the same regression values;
CTest 12/12 (GCC Release). The run with `NR_TEST_GEOMETRY=1` was made before the
password was added to `cups`, which then passed alone with it. Before that, on
`claude-features-v6` (2026-12-31): 4,645 ok without the disc and 6,864 ok with
`NR_TEST_GEOMETRY=1`, zero failures, the same regression images; CTest 12/12
(GCC Release). The two-player races ran once more after that, with six checks
added (lap and place of each player).
Before that, on `claude-features-v5` (2026-12-30): 4,358 ok without the disc and 6,562 ok with
`NR_TEST_GEOMETRY=1`, zero failures, the same regression images; CTest 12/12
(GCC Release here; in the CI GCC on Windows, GCC on Linux also with the
sanitizers, and MSVC). Before that, on `claude-features-v3` (2026-12-28, with DXR): 986 ok without the disc and 3,139
ok with `NR_TEST_GEOMETRY=1`, zero failures, the same regression images; CTest
12/12 (GCC Release and Debug) and 11/11 (MSVC, also with AddressSanitizer).
With the checks of the split-screen sound, the limits and the launcher's
explanations, and of the menus with a model in widescreen
(`claude-features-v4`, 2026-12-28): 1,027 ok without the disc and 3,224 ok
with it, the rest the same. With the upscalers, the HUD apart and the cars in
short parts, the same day: 4,351 ok without the disc (most of the new ones
are cases of `physics parts`) and 6,555 ok with it, zero failures, the same regression
images; CTest 12/12 (GCC, three builds with and without the vendors' kits) and
11/11 (MSVC, also with AddressSanitizer; that build has no SDL and so no
renderers: their files were compiled with MSVC apart, without a warning).
Before that, on `claude-features-v2` (2026-12-23): 986 ok without the disc and 3,139 ok with
`NR_TEST_GEOMETRY=1`, zero failures, the same regression images; CTest
10/10 (GCC Debug and Release with FSR, CAS and Steam Audio) and 9/9 (both
MSVC trees). Before that, at `21aac88` (2026-12-22): 984 ok
without the disc and 3,123 ok with `NR_TEST_GEOMETRY=1`, zero failures
(fewer checks than before because the direct tests of the removed
`race.c` and `geometry_paths.c` routines went with them). Same counts on
the branch `claude-features` with AMD FSR 1.0 and CAS (2026-12-22), in
builds with and without the AMD code; the window checks of those passes are
in [GRAPHICS.md](GRAPHICS.md#validation-2026-12-22).

The game data test also runs the instruction-level model check on the race
RAM: every covered instruction must match the interpreter. For a quick check
without the full suite, dump a RAM image with
`nrengine_headless --ram-at 5600 --screenshot-dir DIR ...` and run
`build/nr_step_check DIR/ram_005600.bin` (keep the image local).
The exact event dispatch of that branch changed `race5600` and both
two-player golden values (see [STATUS.md](STATUS.md#event-horizon-2026-12-21-merged-as-89266c5)).

The CI (`.github/workflows/security.yml`) runs the tests without game data on
Linux and Windows, a Windows build with SDL3 and every renderer
(`windows-gui`), AddressSanitizer + UndefinedBehaviorSanitizer
(`-DNR_SANITIZE=ON`) and CodeQL `security-and-quality` (SARIF kept as an
artifact and checked by `scripts/check_security_sarif.py`). The disc is never
used in CI.

## Hardware reference vectors (local validation)

The GTE was checked against the 1 150 vectors of the `gte/test-all` program of
[ps1-tests](https://github.com/JaCzekanski/ps1-tests) (MIT licence), whose
expected values were recorded on a real console: 0 differences. The CPU memory
access costs were calibrated from the `cpu/access-time` hardware log of the
same project. These files are not part of this repository; the comparison was
done locally.

## Race regression procedure

1. Run the normal suite with `NR_DISC` set to the local CUE and
   `NR_TEST_GEOMETRY=1`. The Windows GCC checkpoint at `6860830` passed
   12,398 checks with zero skipped groups, including the two-player
   checksums and the native progress ceilings.
2. Run the same single-player script with `--profile-stock` and
   `--profile-race`. Verify both checksums against
   [the golden file](../tests/golden_slus01068.txt).
3. Pair the trial capture with the [private AOT run](FORMATS.md#private-strict-race-validation).
   Compare per-PC counts, native attempts, declines and sector reads.
   Equal final pictures alone can hide different execution paths.
4. Run `--strict-manual` separately. Record the first missing path even
   when the paired test passes. The suite covers both
   [two-player scripts](STATUS.md#two-player-observations); profile them
   under separate output names.

## Diagnostics

| Need | Command |
|---|---|
| Check the image | `nrtool info IMG` / `nrtool verify IMG` |
| Captures along the game | `nrengine_headless IMG --frames 6000 --screenshot-every 300 --screenshot-dir out` |
| Look at VRAM | `--vram-at N` |
| Replay a session | `--input-script file.txt` (format in [CONFIG.md](CONFIG.md)) |
| Record the audio | `nrengine_headless IMG --frames 3000 --wav out.wav` (with `--audio spatial=headphones` and other `[audio]` settings the processed output is recorded, at its rate and channels) |
| Find the game's data in RAM | `--ram-at A,B` (RAM and scratchpad), `--gte-log A,B` (every perspective transform), `--voice-log A,B` (sounding SPU voices), `--telemetry N` (speed, lap, camera, placed voices); outputs stay local |
| Look at a track's mesh | `nrtool ctrk-obj IMG CW/LOCGR/GR1.TRK gr1.obj` (keep it local) |
| Game messages (TTY) | appear in the log as `tty` |
| Missing features | "Features NOT implemented" summary on exit |
| Investigate code | `nrtool disasm IMG 800A5440 40`, `--watch-pc`, `--watch-write`, `--trace`, `--dump-hle`, `--profile-pc A,B` |
| Validate a native routine | `--verify-natives` (report on exit); with `--native-trials` from a snapshot: `--save-state-at 5000:FILE` once, then `--load-state FILE --verify-natives --native-trials` (600 frames of the race take about 16 minutes: 896,337 checks, 0 mismatches on 2026-12-23) |
| Compare the GPU renderers with the software one on the mask bit | `NR_TEST_MASK=1` turns both mask settings on for everything drawn; window captures (`--screenshot-at`) at `video.scale = 1`, `internal_resolution = 1`, `scaling = nearest`, one run per `--renderer` (keep them local) |
| Isolate the GPU model / natives | `--gpu-instant`, `--no-native` |
| Compare physics settings | `--save-state-at N:FILE` once, then several `--load-state FILE` runs with different `--overclock` / `--physics-step` and `--screenshot-at` (snapshots hold game memory: keep them local) |
| Complaints of Vulkan | `NR_VK_DEBUG=1` with Khronos' validation layer installed: they go to the log. `NR_VK_DEVICE=n` takes another card, `NR_VK_NO_RAYS=1` leaves its ray tracing out |
| Look inside the scene effects | `NR_SCENE_DEBUG=N` shows a buffer instead of the picture (1 depth, 2 normal, 3 class, 5 occlusion, 6 motion, 8 probe, 9 ray-traced sun, 11 the view by rays with `rt_light`; list in `scenefx.fx`); `NR_GPU_TIME=1` logs the drawing time including the graphics card (OpenGL) or the time the card itself worked, with the passes with rays apart (Direct3D 12) |
| Reproduce a launcher UI problem | build with `-DNR_TEST_HOOKS=ON` (the hooks are not compiled otherwise), then `NRLAUNCHER_TEST_CLICKS="x,y;x,y"` (window pixels, one click every 8 frames), `NRLAUNCHER_SCREENSHOT=out.png NRLAUNCHER_SCREENSHOT_FRAME=N`, `NRLAUNCHER_AUTOPLAY`, `NRLAUNCHER_TEST_POINTER="x,y"` (the pointer rests there), `NRLAUNCHER_TEST_AUDIT=1` (lists every control or choice without an explanation, in every language, and ends; works with `SDL_VIDEO_DRIVER=dummy`); `NRLAUNCHER_TAB`, `NRLAUNCHER_LANG` and `NRLAUNCHER_SHOW_PREPARED=1` (rows of features this build cannot run) work in every build; add `-DNR_SANITIZE=ON` to catch memory errors |
| Look at the limits at work with little load | with `-DNR_TEST_HOOKS=ON`: `NRENGINE_TEST_HIDDEN=1` (no window), `NRENGINE_TEST_SLOW=N` (everything N times slower), `NRENGINE_TEST_LOAD=N` (the limit sees N times the work), `NRENGINE_TEST_OWN_TIMERS=1` (OpenGL measures), `NRENGINE_TEST_UI="N:what,..."` (at turn N of the main loop: `esc`, `enter`, `up`, `down`, `left`, `right`, `click=X/Y` in thousandths of the window, `close` the window, `shot=FILE.png`); `log_level = 3` writes the figure once a second |
| Engine log of a launcher session | `nrengine.log` in the settings folder (the previous one is `nrengine.log.1`) |
| After a crash | `<program>-crash-<date>.txt` in the settings folder: version, commit, cause, last log lines and where to report |
