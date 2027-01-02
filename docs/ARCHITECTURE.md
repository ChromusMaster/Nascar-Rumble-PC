# Architecture

## Overview

```
  ┌──────── launcher ────────┐        ┌──────────── platform ─────────────┐
  │ src/launcher (nrlauncher)│ starts │ src/platform/sdl2/main_sdl.c       │
  │ settings UI, l10n, fonts,│───────►│  window, audio, input, pause/quit, │
  │ disc check, controller   │ token  │  59.817 Hz pacing (nrengine)       │
  │ setup → nrengine.ini     │        │ src/app/main_headless.c (no window)│
  └──────────────────────────┘        └─────────────────┬──────────────────┘
                                                        │ nr_app_* (frame by frame)
                                      ┌─────────────────▼──────────────────┐
                                      │ src/app/app.c  options, INI, disc  │
                                      │  identification, EXE load, scripted│
                                      │  input, PNG/WAV, snapshots         │
                                      └───┬───────────────┬──────────────┬─┘
                                          │               │              │
                       ┌──────────────────▼─┐  ┌──────────▼─────────┐  ┌─▼──────────────────┐
                       │ src/disc           │  │ src/psx (core)     │  │ src/native         │
                       │ CUE/BIN/ISO/CHD,   │◄─┤ CPU, GTE, GPU,     │◄─┤ game routines in C │
                       │ ISO9660, identify, │  │ SPU, MDEC, CD, DMA,│  │ (registry with     │
                       │ gamedata selection │  │ timers, SIO, HLE   │  │ code signatures),  │
                       └────────────────────┘  └─────────┬──────────┘  │ steady physics step│
                                                         │             └────────────────────┘
                                               ┌─────────▼───────────┐
                                               │ src/render  command │
                                               │ list, software and  │
                                               │ GPU replay, postfx  │
                                               └─────────────────────┘
```

The **core** (`nrcore`, a static library) depends on no external library and
no operating-system API beyond the C standard library; the isolated exceptions
are UTF-8 paths and user folders (`src/common/common.c`, `paths.c`) and
process start-up (`proc.c`). Everything that touches the user (video, audio,
input, real time) lives in the platform layer and the launcher, which can be
replaced without touching the core.

## Modules

| Folder / file | Role |
|---|---|
| `src/common` | types, log, "not implemented" registry, CRC32, SHA-1, PNG, INI (with comment-preserving update), UTF-8 files, portable/XDG/AppData paths (`paths.c`), process start with a private child environment and launcher session token (`proc.c`), race-free reads under a base folder (`nr_read_file_under`), crash reports and error summary with the issue address of the build (`crash.c`) |
| `src/disc/disc.c` | CUE sheets with one or several files and data/audio tracks (`INDEX 00/01`, `PREGAP`), raw BIN (2352) and ISO (2048) images, table of contents, sector reads, ISO9660 (bounded records, loop detection); virtual CD layer for mods |
| `src/disc/gameid.c`, `manifest_slus01068.c` | identification: EXE SHA-1, name+size+CRC32 of the 108 files (metadata/hashes only) |
| `src/disc/discsel.c` | Silent Hill-style disc selection (`gamedata/`, `disc_image`, detection by content) |
| `src/psx/cpu.c` | R3000A interpreter: load and branch delay slots, exceptions, COP0, COP2 transfers; memory-access costs and instruction-cache model; interruptible native time (`stall`) |
| `src/psx/bus.c` | memory map (2 MB RAM mirrored, scratchpad, I/O), memory/cache control registers |
| `src/psx/gte.c` | complete GTE: all commands, 44-bit MAC, saturation, FLAG, UNR division |
| `src/psx/gpu.c` | GP0/GP1, rasteriser (triangles, rectangles, lines; Gouraud, 4/8/15 bpp textures, CLUT, texture window, semi-transparency, dithering, mask), VRAM transfers, NTSC video timing and **drawing-time model** |
| `src/psx/spu.c` | 24 ADPCM voices, Gaussian interpolation, ADSR, volume sweeps, pitch modulation, noise, IRQ, capture, reverb (at 22.05 kHz between the console's 39-tap FIR filters), CD audio input; an output path for the host (voices apart for the 3D audio, never read back by the emulation) |
| `src/psx/mdec.c` | MDEC: quantisation/scale tables, RLE, IDCT, 4/8/15/24 bpp output |
| `src/psx/cdrom.c` | CD controller (commands, INT1..5, data FIFO, 1x/2x sector timing), CD-DA playback (Play/Forward/Backward, autopause, report), XA-ADPCM decoding, CD volume matrix |
| `src/psx/pgxp_cpu.c` | PGXP: the precision of a vertex followed through the instructions of the CPU |
| `src/psx/dma.c`, `timers.c`, `sio.c` | DMA (block, request, linked list, OTC), root counters, controller port (digital controller, and DualShock with its configuration mode and motors) |
| `src/psx/hle_bios.c` | HLE kernel: A/B/C tables, exception chains with 4 priorities, events, minimal threads, HookEntryInt/ReturnFromException, pads (InitPAD/StartPAD), file-level memory cards, TTY |
| `src/psx/overrides.c` | native replacement mechanism, observers and verification mode (native first, then the original run to where it stopped, machine and devices restored in between); event horizon and charging of native time |
| `src/psx/psx.c` | event scheduler, interrupt controller, frame loop, machine snapshots (every index validated on load) |
| `src/native/native.c` | registry of SLUS-01068 native routines |
| `src/native/pace.c` | steady physics step (two observers in the game's frame-timing routine) |
| `src/native/parts.c` | the cars' step in shorter parts, with the collisions tested in each (observers in the game's own loop) |
| `src/native/extras.c` | what the original left unused: a truck without a place in the roster, and six lines of the narrator |
| `src/native/widescreen.c` | widescreen view tests (one observer in the game's camera setup) |
| `src/native/game_geometry.c` | native race routines (`engine.native_trials`); other race routines run through the instruction-level models |
| `src/native/step.c`, `step_ranges.c` | instruction-level models: continue declined native calls in C and run the model-only routines, decoded at run time from the user's disc |
| `src/formats` | decoders of the game's formats, used by native routines and `nrtool` |
| `src/app` | integration: options, identification, loading, captures, WAV audio, audio rate control (`audio_sync.c`), the game's state in RAM (`gamestate.c`), the audio output (`audio_out.c`) |
| `src/mods/mods.c` | `mods/Language` and other mods: texts (native GetText, EXE messages in RAM) and replacement files |
| `src/render/rlist.c` | drawing command list recorded by the emulated GPU (side channel; does not affect emulation) |
| `src/render/swr.c`, `postfx.c`, `gfx.c`, `pgxp.h` | software enhanced renderer (multithreaded), post-processing, adjustments (plus the MSAA and anisotropic-filtering rules), vertex precision cache |
| `src/render/gpucaps.c`, `upscale.c` | GPU identification (NVIDIA RTX series, AMD RDNA 2 to 4) and rules of the temporal upscalers (DLSS, FSR 2/3/4): which card, which renderer, which sizes; see [GRAPHICS.md](GRAPHICS.md#temporal-upscalers-dlss-fsr-2-fsr-3-fsr-4) |
| `src/platform/drawer.c` | the thread that draws and shows a field while the next one is emulated |
| `src/platform/upscalers.c` | DLSS and FSR 2/3/4 on Direct3D 12 and Vulkan: loads the library that the player supplies and runs it (`NR_DLSS`, `NR_FFX`) |
| `src/disc/chd.c`, `chd_lzma.c`, `chd_flac.c`, `src/common/inflate.c` | CHD v5 disc images and the LZMA, FLAC and DEFLATE decoders they need (own code) |
| `src/render/texrep.c`, `src/mods/assets.c` | asset packs: texture identification, dump and atlas (texrep); sounds, `.AV` streams and the sound dump (assets) |
| `src/app/gamestate.c` | the game's data in RAM (docs/RAM_MAP.md): telemetry, test checks, cheat names, cars, cameras, the game's sound records |
| `src/app/audio_out.c`, `src/audio/spatial.c`, `rtscene.c`, `steamaudio.c` | audio output: the SPU's output path processed (rate, channels, 3D placement, ray-traced acoustics on the track mesh with a material per face from its texture); Steam Audio as an optional engine (docs/AUDIO.md) |
| `src/formats/eares.c` | `Cpag` texture pages and the `Ctrk` centre line |
| `src/render/edgefilter.h`, `film.c` | the texture filter with smooth outlines (software version; the shaders have the same), and the films without the marks of their compression |
| `src/render/fxaa.c` | FXAA on the picture, in software and as shaders for every API (own implementation) |
| `src/render/fsr1.c`, `cas.c`, `ffx.c` | AMD FSR 1.0 window scaling and AMD FidelityFX CAS: rules, AMD headers embedded at build time (`NR_FSR`, `NR_CAS`) and the choice of passes per frame; the passes themselves are in the GPU renderers; see [GRAPHICS.md](GRAPHICS.md#amd-fsr-10-and-amd-fidelityfx-cas) |
| `src/render/gpu_replay.c` | command-list replay shared by the OpenGL, Vulkan and Direct3D renderers (mask bit included: set and check, primitives and copies) |
| `src/render/scenefx.c`, `scenefx.fx`, `scene_settings.c`, `scene_files.c`, `dynres.c` | scene effects of the GPU renderers: the chain of passes, the game's own effects over the lit picture, their shaders (one source for every API, turned into `scenefx_src.h` by `scripts/gen_scenefx.py`), the `[scene]` settings, `.hdr` and `.cube` files; dynamic resolution; see [GRAPHICS.md](GRAPHICS.md#scene-effects) |
| `src/app/scene_track.c`, `trackmesh.c`, `scene_light.c`, `src/render/scene.h` | what the effects know of the scene: camera, objects, smoke and depth of each transform, the game's sun, surfaces; the mesh of the track (also for the audio); its light baked with rays |
| `src/app/gamescene.c`, `scene_geom.c`, `src/render/tess.c`, `wear.c` | the 3D built again from the game's data in RAM: reader, geometry of each frame (track, models, the body of the tornado, grass, marks), curved patches, pictures of a worn road |
| `src/platform/win32/d3d12_dxil.h` | generated by `scripts/gen_dxr.py`: the programs with rays compiled for DXR (Direct3D 12) |
| `src/render/rtgeo.c`, `src/mods/models.c` | meshes for the rays; models of the user's own (OBJ) and their dump |
| `src/audio/ambience.c` | synthesised rain and wind of the scene effects |
| `src/platform/sysinfo.c`, `nr_sdl.h` | the computer's processor, memory and graphics card; one interface for SDL2 and SDL3 |
| `src/platform/gpuload.c`, `src/render/gpulimit.c` | how much the graphics card works for the game (any API), and what the limit chosen by the player gives up to stay below it |
| `src/platform/present.c` | what a finished frame gives a renderer to show, and settings it cannot do; shared by the window and `tests/render_check.c`. Built with the renderers as the library `nrvideo` |
| `src/platform/video.h`, `sdl2/vb_software.c`, `sdl2/vb_opengl.c`, `gl_shaders.h`, `vulkan/vb_vulkan.c`, `win32/vb_d3d9/10/11/12.c`, `win32/d3d_common.c`, `win32/d3d_shaders.h` | presentation renderers |
| `src/platform/vulkan/vk_glsl.c`, `spirv.h` | the GLSL of the Vulkan renderer, and the same compiled (`scripts/gen_spirv.py`) |
| `src/input` | controllers: SDL game controller/joystick, direct HID (`hidraw.c`: Windows SetupAPI + `hid.dll`, Linux hidraw with our own descriptor parser `hidparse.c`), bindings and port configuration |
| `src/ui` | in-game overlay: dialogs (close, save the state, open the last one) in the launcher's language and fonts, FPS counter, messages (public-domain 8×8 font) |
| `src/launcher` | launcher: immediate-mode UI (`lui.c`), TrueType text with the embedded NREngine Sans font and system fonts as fallback (`ltext.c`, `lfont.c`, `stb_truetype.h`), translations (`l10n.c`, `l10n_tables.inc`), tabs and engine start (`launcher.c`) |
| `src/tools/nrtool.c` | disc inspection tool and `export-text` |
| `tests/` | `test_main.c` (unit tests and the game regression suite), `test_play.c` with `play.c` (the modes of the game played to the end: menus, races, results, unlocks; every button), `nr_gdb.c` (this engine behind the GDB remote protocol, for `scripts/ref_compare.py`, which runs it in step with another emulator; `scripts/picture_compare.py` takes the same pictures from both), `test_regressions.c` (fixed defects, CD audio, crash report), `test_savestate.c` (save states and dialogs), `test_scene.c`, `test_geometry.c` (scene effects), security tests for config, fonts, mods, renderer, atomic writes; see [TESTS.md](TESTS.md) |
| `packaging/` | `.desktop` entry, icon, udev rule, Debian `postinst` |

## Start-up

1. The launcher writes `nrengine.ini`, creates a random 128-bit session token
   and starts `nrengine --launcher-session <token>` with the same token in the
   environment. The engine refuses to run without a matching pair and starts
   the launcher instead.
2. `nr_app_start`: opens the image, mounts ISO9660, identifies the game and
   refuses invalid images with a clear message.
3. Creates the machine (`psx_create`) and builds the HLE kernel in kernel RAM
   (0x0000–0xFFFF: vectors, A/B/C tables, stubs, exception handler in MIPS
   code, control blocks).
4. Reads `SYSTEM.CNF` and the executable **from the user's image**, copies the
   text segment to 0x80010000 and starts at its entry point with the state the
   BIOS would leave (stack, GP, SR with interrupts enabled, CD interrupts
   enabled).
5. Registers the native routines and observers whose code signatures match,
   writes the translated texts in memory, and then what `game.lost_truck` and
   `game.lost_lines` ask for.

## Execution

Threads: the emulated machine (CPU, GTE, GPU, SPU, CD-ROM, timers) runs on
one thread, on purpose: its parts interact every few hundred cycles and any
change of order would change the game. Host work runs elsewhere: the
software renderer and the post-processing split each picture across a pool
of threads (`src/common/thread.c`, `nr_pool`), the GPU renderers hand their
work to the graphics card, the light baked for the scene effects is worked out
by a thread (`src/app/scene_light.c`, `nr_worker`), and the processed audio has
a thread of its own (`nr_worker`, [AUDIO.md](AUDIO.md)) that receives each
frame's samples and scene through a queue.

- `nr_app_frame` runs the machine up to the next VBlank (one NTSC field of
  263 lines × 3413 video cycles × 33 868 800 / 53 693 175 ≈ 566 204 CPU
  cycles, i.e. 59.817 Hz).
- Periodic events (GPU line, SPU, CD sectors) are rescheduled from their **due
  time** (`psx_schedule_periodic`), not from when they were serviced.
- The CPU runs in blocks until the next scheduled event (VBlank, line, timer,
  CD sector, DMA end, SPU audio); an event scheduled during a block also ends
  it, so every event is dispatched right after the instruction that reaches
  it. Peripherals are synchronised on demand.
- Kernel instructions with the reserved opcode `0x1B` (only at addresses
  < 0x10000) branch to the HLE functions in C.
- Calls to addresses registered as native run the C function and return like
  `jr ra`. Their modelled execution time is **consumed as stall cycles** while
  interrupts keep being serviced, exactly as if the original code were still
  running; this is what keeps CD streaming (and so the intro video) at the
  right speed. Routines that touch only memory may run across events they
  cannot observe; when a native routine declines, the instruction-level
  models continue the call in C ([NATIVE.md](NATIVE.md)).
- Observers run C code at an address and then let the original instruction
  execute (used by the steady physics step and by the BS table capture).

### Headless execution paths

The race profiler can intercept an entry, execute a bounded C99 path and
resume at a continuation PC. The next device deadline limits how much
work fits. An interrupted call retains its return PC and outstanding cycles.
Advancing a poll past DMA completion could expose a different status value.

Private ahead-of-time builds replace instruction dispatch with compiled
blocks while retaining the register file, delay slots, caches and device
scheduler. [Manual auditing](NATIVE.md#headless-race-trials) stops before
dispatch and exposes gaps that compiled execution would otherwise cover.

## Timing

Pace fidelity (the race running at ~40 fps, the countdown at 60) depends on:

- **CPU**: base cost of one cycle per instruction, plus memory-access costs
  calibrated from the hardware log of the `cpu/access-time` test of
  ps1-tests (RAM ≈ 5 cycles per load, scratchpad 1, I/O 3, CD-ROM 8/14/26,
  SPU 18/18/39, BIOS 8/13/25, EXP1 7/14/26 for 8/16/32-bit), and an
  **instruction-cache model** (256 lines of 4 words; a miss costs
  3 + remaining words) for cached RAM fetches. Uncached and BIOS fetches cost
  the uncached access time.
- **GPU**: every command accumulates an estimated time (16 set-up cycles + 1
  or 2 per pixel, +1 with semi-transparency; fills 0.5/pixel; VRAM copies
  2/pixel). Until it elapses GPUSTAT reports busy and DMA2 completion is
  delayed — the game then waits as on the hardware.
- **DMA / MDEC / CD**: data is transferred at once; completion (busy bit and
  IRQ) is delayed by a time proportional to the amount.

Details and uncertainties in [STATUS.md](STATUS.md).

## Crash and error reports

Every program calls `nr_crash_init` first (`src/common/crash.c`). On a crash
(Windows: unhandled exception; POSIX: SIGSEGV, SIGBUS, SIGFPE, SIGILL,
SIGABRT) it writes `<program>-crash-<date>.txt` in the user folder: version,
commit, system, cause (exception code and module offset, or the signal), the
last 64 log lines (kept in a ring buffer by `nr_log`) and how to report. When
errors were logged, `nr_app_shutdown` ends `nrengine.log` with the same
instructions. The report address and the commit are fixed at configure time
from `git remote get-url origin` (a fork points to itself) unless
`-DNR_ISSUES_URL` is given; the CMake output shows the address.

## Compatibility × enhancements

The default is **compatibility**. The picture enhancements
([GRAPHICS.md](GRAPHICS.md)) work like this:

```
emulated GPU ──► console VRAM 1024×512 (what the game reads; always the same)
     │
     └─ side channel: nr_rlist (polygons, sprites, uploads, copies…)
              │
              ├─► software: src/render/swr.c (high resolution + AA) ─► postfx ─► window
              └─► OpenGL / Vulkan / D3D9..12: gpu_replay.c ─► shaders ─► window
```

The side channel only reads what the emulated GPU already decided to draw;
nothing flows back into the machine. Documented exceptions: widescreen
(changes the GTE projection and the game's horizontal view tests), 60 fps
mode (faster CPU, instant GPU), the steady physics step (on by default;
`engine.physics_step = original` turns it off) and the diagnostic options
`--gpu-instant`, `--no-native`. Language mods
change texts in memory and files served by the virtual CD — never the image.
