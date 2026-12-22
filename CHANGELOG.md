# Changelog

All notable changes to NR Engine. Dates are YYYY-MM-DD. The numbering
restarted at 0.0.4-alpha01 (builds 0.1.0 to 0.3.3 were internal); the Debian
package uses the epoch `1:` so that `1:0.0.5~alpha` replaces 0.3.x and
0.0.4.

Tags: `0.0.4-alpha01` is the commit that sets that version (f9d0ad8).
`0.0.4-alpha` points to ce3e705 (the 0.3.3 merge) and `0.0.3-alpha` to
853f853 (a commit of the `fix/0.3.2-memcard-seam` branch that is not in
`main`); both are kept so that existing links and releases keep working.

## 0.0.5-alpha (merged into `main` as `21aac88`, 2026-12-22, not released)

- Version 0.0.5-alpha (Debian `1:0.0.5~alpha`). It covers every change
  below since 0.0.4-alpha01, above all the exact event dispatch (new golden
  values), the native race routines with zero refused calls, complete PGXP
  and widescreen, and a repository without any translation of game code.
- Merge validation (2026-12-22): GCC 16.2 and MSVC build with warnings as
  errors; CTest 7/7 (GCC) and 6/6 (MSVC); `nrtests` 984 ok without the disc
  and 3,123 ok with it and `NR_TEST_GEOMETRY=1`, zero failures; golden values
  unchanged. Documentation refreshed after the merge.
- PGXP is complete (no longer experimental):
  - the projection cache is open-addressed and keeps every vertex for four
    display flips: the next frame's projections no longer overwrite
    vertices the GPU is still drawing, and vertices of different depths on
    the same pixel are all kept, each polygon taking the depths that agree
    (`nr_pgxp_choose`);
  - vertices the game derives from projected ones (billboard corners,
    midpoints, unpacked and repacked coordinates) are followed through the
    CPU (`src/psx/pgxp_cpu.c`, also called by the instruction-level
    models) and added to the cache;
  - polygons with some vertices unknown keep the precise positions within
    one pixel and get an estimated depth when the known depths agree;
    billboards get their sub-pixel position; 2D drawn after the last
    projected polygon (the HUD) is drawn where the game placed it, even
    where its vertices fall on projected pixels by chance;
  - 5 600-frame race with `--pgxp`: 99.87 % of the textured 3D area is
    drawn with precise positions and perspective (0.13 % affine);
  - cost cut from 48.3 s to 33.2 s for that race (25.1 s without PGXP): a
    presence filter, lookups bounded by how far the live generations'
    stores went, and CPU tracking only for the instructions it follows.
- Widescreen is complete (no longer experimental): the HUD and other 2D of
  a 3D frame are narrowed around the screen centre, billboards around their
  own centre, and frames that are mostly 2D (menus, loading screens,
  movies) are shown at 4:3 with the GTE not narrowed meanwhile. Every
  presenter honours the 4:3 frames (`nr_video_frame_rect`); widescreen
  forces the 16:9 aspect. New unit test `pgxp frame`.
- No game instruction words in the repository: routine signatures are the
  CRC32 of a range of the expected code (`psx_code_matches`), in
  `native.c`, `pace.c`, `widescreen.c` and `mods.c`; mnemonics removed from
  comments.
- `src/native/geometry_paths.c` removed: it was a register-level translation
  of five game routines (ObjectVisibility, ObjectDispatch, ObjectEffects,
  SubdivideFace, SectorFaces). Those routines now run through the
  instruction-level models decoded from the user's disc (their ranges were
  already in `step_ranges.c`, unchanged). With `--native-trials` the
  5 600-frame race gives byte-identical frames and the same speed (12.3 s
  against 12.4 s).
- Repository history rewritten (2026-12-22, with the user's approval):
  `src/native/geometry_paths.c` and `src/native/race.c` are replaced in
  every past commit by a stub that keeps the build working (the routines
  run through the instruction models where they exist). Every commit since
  2026-12-16 has a new hash; the hashes cited in these documents were
  updated (`eca2133` became `89266c5`, `daf7a15` became `6860830`). Tags are
  unchanged.
- `src/native/race.c` removed for the same reason: 23 routines (terrain
  edges and sides, CD-ROM command and status, pad and serial I/O, text
  lookup, sprite packets, dithering, disc transfer, ...) written as blocks
  indexed by game address. They run through the instruction-level models
  (`MODEL_ONLY` in `scripts/gen_steps.py`; `step_ranges.c` unchanged).
  Frames are byte-identical in the single-player and two-player races;
  `--native-trials` is about 8 % slower (13.2 s against 12.2 s for the
  5 600-frame race), mostly because the models run the wait loops that
  race.c skipped to the next event.
- Widescreen: no more missing terrain or objects at the left and right edges.
  The game tested points against its own 4:3 view before projecting them,
  so everything only inside the wider view was dropped. An observer in the
  camera setup (`80016B54`, `src/native/widescreen.c`) now replaces, while
  widescreen is on, the lens values that every horizontal view test reads
  at `800AFA30` (object and terrain-sector sphere tests, terrain vertex
  outcodes through the scratchpad copy) with those of a view at least 4/3
  wider. In ten race moments compared at the same game state, 29.5 % of the
  pixels in the outer eighths of the picture filled in, a much wider test
  changed none of them, and about 1 % more GPU primitives are drawn. The
  native routines read the same values (identical frames with
  `--native-trials`). Widescreen off is unchanged (all golden values hold);
  a unit test checks the lens calculation and that the observer changes
  nothing while widescreen is off.

## Main after the `claude-fixes-5` merge

- Documentation refreshed after the `claude-fixes-5` merge: current
  measurements, test results and CI status; validation notes no longer name
  the test machine's graphics card.

## Merged (branch `claude-fixes-5`, `89266c5`)

- Exact event dispatch: an event scheduled during a CPU slice now ends the
  slice, so every event is dispatched right after the instruction that
  reaches it, whatever the slicing. Golden values updated:
  `race5600=6FA475B2`, `race2p_early5600=EB4EC43C`,
  `race2p_late5600=B35925F2` (`boot400` unchanged). The run without
  overrides now also ends on `6FA475B2`.
- Native race routines that touch only memory run across events that
  cannot be observed (`psx_native_horizon`); routines that read devices
  stop at the events that change them (`psx_override.watch`). Calls inside
  an interrupt handler no longer refuse while the interrupted routine owns
  the stall. Refused calls: 9.66% -> 1.22% (single player), 9.52% -> 1.21%
  and 9.55% -> 1.20% (two players), 9.79% -> 1.06% over the one-lap race,
  with identical frames. Ceilings in `tests/test_main.c` lowered.
- Instruction-level models ("Passo", `src/native/step*.c`): C functions with
  the interpreter's exact semantics and timing for each MIPS instruction
  kind, decoded at run time for the native race routines and their callees
  (18,753 instructions; the repository lists only addresses and CRC32
  values). They continue in C every call a routine-level native declines,
  so refused calls drop to 0 in all test scripts and over the one-lap race,
  with identical frames. Rewritten code (mods, cheats) is decoded again
  before it runs. `nr_step_check` and the game data test compare every
  covered instruction with the interpreter.
- A load in its delay slot completes before a native routine whose first
  instruction does not use its register. `SpritePacket` accepts a stack in
  the scratchpad, `TerrainSides` checks the actual SUB overflow,
  `ShadeTriples` accepts counts of zero or less, `PollStatus` covers the
  idle state-1 wait and `WaitForCounter` models the load that crosses an
  event.
- Documentation refreshed after the `claude-fixes-4` merge: test results at
  `6860830`, the one-lap race and player test build validation, the x1 CPU
  rule for the native race routines and the game test duration.

## Merged (branch `claude-fixes-4`, `6860830`)

- Game data tests now run the two split-screen scripts and check their
  frame 5,600 VRAM CRCs against new golden values
  (`race2p_early5600=9A4F5F9C`, `race2p_late5600=18A8AAB2`).
- With `NR_TEST_GEOMETRY=1`, the single-player and both two-player races fail
  if interpreted instructions or refused native calls exceed the recorded
  ceilings (the 2026-12-18 checkpoint).
- The memory card test reads the card from the engine's data folder, so it
  also passes when the tests run outside the build folder.
- Explained the final checksum `B44C90EC` of runs without overrides: the
  native BS decoder output is identical, but its per-call time model
  shifts interrupts (measurements in docs/NATIVE.md). Golden values
  unchanged.
- Added `--native-trials` and `engine.native_trials` (off by default) to run
  the experimental native race routines outside the profiler, including in
  the windowed engine started by the launcher. Alpha: problems are expected.
- Added the CMake option `NR_NATIVE_TEST_BUILD` for player tests. It fixes
  the CPU at x1, the original fps and GPU timing, and keeps those routines
  on. With a 4x CPU they declined 97.8% of calls (9.5% at x1).

## Merged (native race diagnostics, GPT-Astra-Features, `190db77`)

- Added headless trials for geometry, lighting, terrain, video, timers,
  controller transfers and CD commands. The playable defaults stay unchanged.
- Added paired profiling, private ahead-of-time (AOT) validation and a
  manual-only stop on the first uncovered instruction.
- Preserved pending stalls across nested serial and CD calls. The
  [reference run](docs/STATUS.md#native-race-checkpoint) passed both VRAM
  checks and brought refusals below 10%.
- Exercised split-screen racing with two scripted controllers.

## Merged (branch `claude-fixes`, pull request #3, `a5c87d4`)

Result of a full audit of the repository. Verified with GCC 16.2 + SDL3 on
Windows with warnings as errors, 7/7 test programs, and the game test suite
with the reference disc (golden VRAM CRCs `boot400=9B2E1255`,
`race5600=50A0F62F` unchanged).

### Added
- AMD FSR 1.0 preparation: "AMD FSR 1.0" as a scaling filter on OpenGL and
  Direct3D 10/11/12 (`video.scaling = fsr1`, `video.fsr1_sharpness`,
  `--fsr-sharpness`), sharpness row in the launcher, `NR_FSR`/`NR_FSR_SDK_DIR`
  (AMD code outside the repository). No renderer runs FSR yet; bilinear is
  used meanwhile.
- Upscaler preparation: one "Upscaler" row (NVIDIA DLSS on RTX 20+, AMD
  FSR 2 and FSR 3 on any GPU, AMD FSR 4 on Radeon RX 9000 / RDNA 4) listing
  only what the GPU and renderer support, with mode (Native DLAA/Native AA,
  Quality … Ultra Performance), frame generation (DLSS 2x on RTX 40+, 3x/4x on
  RTX 50+; FSR 3/4 2x; Direct3D 12) and DLSS model (CNN/transformer). GPU
  vendor/device detection (`src/render/gpucaps.c`), `video.upscaler*`,
  `video.frame_gen` and `--upscaler*` options, `NR_DLSS`/`NR_DLSS_SDK_DIR`
  and `NR_FFX`/`NR_FFX_SDK_DIR` (SDKs outside the repository). No renderer
  runs an upscaler yet.
- AMD FidelityFX CAS preparation: Effects tab toggle and strength on the GPU
  renderers (`video.cas`, `video.cas_sharpness`, `--cas`), not applied with
  FSR 1.0; `NR_CAS`/`NR_CAS_SDK_DIR` (AMD code outside the repository).
- Anisotropic filtering preparation: 2x/4x/8x/16x on the GPU renderers for 3D
  textures with bilinear filtering (`video.anisotropy`, `--anisotropy`), done
  in the shader when implemented (the textures are decoded there).
- MSAA preparation: "Anti-aliasing (MSAA)" 2x/4x/8x next to SSAA on the GPU
  renderers (`video.msaa`, `--msaa`); not drawn yet.
- CD-DA playback (Play, Forward, Backward, autopause, report mode) and the
  full table of contents (GetTN/GetTD/GetlocP per track).
- XA-ADPCM decoding (4/8-bit, mono/stereo, 37800/18900 Hz, file/channel
  filter), mixed into the SPU through the CD volume matrix.
- CUE sheets with several files and tracks (`AUDIO`, `INDEX 00/01`,
  `PREGAP`); absolute `FILE` paths.
- Crash reports (`<program>-crash-<time>.txt`) and an error summary at the
  end of `nrengine.log`, both saying where to report: the issues page of the
  repository the build came from (forks report to themselves) or
  `-DNR_ISSUES_URL`.
- D3D9/10/11/12 device-loss detection; the renderer is started again.
- CMake options `NR_WERROR`, `NR_TEST_HOOKS`, `NR_SANITIZE`,
  `NR_DEB_MAINTAINER`, `NR_ISSUES_URL`.
- `tests/test_regressions.c`; CI job `windows-gui` (MSYS2, SDL3, Direct3D,
  OpenGL); `memory.md`, `AGENTS.md`, `CLAUDE.md`.

### Fixed — data safety and security
- Memory cards are never overwritten: a file of another size is kept as
  `<name>.bak`, an unreadable file leaves the slot empty.
- Disc/format parsers: heap overflow in `nr_ctrl_extract`, endless loops on
  wrapping chunk sizes (CTRL, SWVR), ISO9660 name read past the record,
  directory loops; HID report descriptors with huge counts; every index of a
  save state is validated before it is used.
- udev rule: Sony and Nintendo only by controller product ID; vendors that
  also make keyboards (8BitDo, Mad Catz, Saitek) removed.
- Mod files and launcher catalogs are read without a check-then-use window
  (`nr_read_file_under`).
- Child processes get a private environment (the launcher token no longer
  changes the parent's environment).

### Fixed — robustness
- Unchecked allocations in the core, frontend and launcher; DMA block
  transfers capped; MDEC buffers grow safely.
- Configuration rewrite: commented examples no longer create duplicate keys,
  new keys go after the last key of their section, values with spaces or
  quotes survive, one bad entry no longer discards the file.
- Windows portable mode is never used under Program Files; `C:foo` is
  relative; UNC paths; missing `HOME`.
- 64-bit file sizes; `fclose`/`fwrite` errors; atomic writes sync the folder,
  respect the umask and refuse links; UTF-8 remove/rename on Windows.
- Save states are written atomically with a little-endian header.
- Frame pacing without drift; audio wait limited to one frame; F12 never
  overwrites a screenshot; invalid command line shows a message box.
- Launcher: failed settings save stops the launch; the previous log is kept
  as `nrengine.log.1`.
- Emulation: 8/16-bit writes to the upper half of I_MASK; scratchpad through
  KSEG1 for every access width; cache isolation for LWL/LWR/LWC2/SWC2; timer 1
  vblank update done once.
- Mods: `[options]` apply to their own file; texts are written again after a
  save state is loaded; longer executable translations are rejected (as
  documented).

### Changed
- `NR_WERROR` is OFF by default (user and package builds); CI,
  `scripts/build.sh` and `scripts/build_windows.bat` turn it on.
- Test hooks (`NRENGINE_TEST_ESC_AT`, `NRLAUNCHER_AUTOPLAY`,
  `NRLAUNCHER_TEST_CLICKS`, `NRLAUNCHER_SCREENSHOT`) exist only with
  `-DNR_TEST_HOOKS=ON`.
- CI actions pinned by commit SHA; the CodeQL job keeps its
  `security-and-quality` SARIF as an artifact and the gate, without
  uploading (the repository's CodeQL default setup owns the Security tab).
- Removed `docs/validation/` (logs of an external 0.3.2 build) and the dated
  reports, whose content is summarised below.

## 0.0.4-alpha01 — 2026-10-22
- Version renumbered to make the alpha stage clear; README rewritten with
  launcher screenshots.

## 0.3.3 — 2026-10-22
- Tone mapping on linear luminance, normalised to white, never out of range;
  colour grading keeps luminance (software, GLSL, HLSL SM3/SM4 match).
- PGXP cache entries expire after two display flips; conflicting depths
  disable an entry; statistics at exit.
- `src/platform/sysinfo.c`: RAM, CPU threads and GPU memory detection; the
  launcher only offers resolutions/anti-aliasing that fit.
- Warnings as errors (`NR_WERROR`), `-Wno-*` suppressions removed;
  `_WIN32_WINNT=0x0601` (Windows 7 minimum).
- `.deb` for SDL3 (`build_deb.sh`, Docker scripts); `docs/CODE.md`.

### Remediation, SDL3 and MinGW fixes (2026-10-21/22, in 0.3.3)
- Configuration reader/writer with bounded buffers and atomic replacement.
- Software renderer: widened VRAM offset arithmetic, checked allocation and
  replay invariants; render list budget checked before growth.
- `stb_truetype.h` local patch: checked bitmap sizes, packing and SDF
  parameters; launcher font loading validates SFNT/TTC tables.
- Audio resampler read before its input at position -1 (found with ASan).
- Language packs: UTF-8/escape validation, safe overlay paths, external
  `launcher.ini` catalogs (`docs/TRANSLATIONS.md`).
- Executable icons for `nrlauncher` and `nrengine_headless`.
- SDL3 support through `src/platform/nr_sdl.h` (SDL2 still supported),
  `NR_SDL_VERSION=AUTO|2|3`, `NR_REQUIRE_SDL`; `build_windows.bat` finds SDK
  layouts.
- MinGW format and size warnings fixed in `swr.c` and `common.c`.

## Launcher font — 2026-10-20
- NREngine Sans, an original typeface embedded in `src/launcher/lfont.c`
  (`scripts/gen_launcher_font.py`), system fonts as fallback.

## 0.3.2 — 2026-10-16
- HLE kernel memory-card events follow the retail BIOS sequence; saving and
  loading work.
- Texture coordinates clamped above 1x: no seam in two-polygon backgrounds.

## First playable version — 2026-10-16
