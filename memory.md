# memory.md — shared project memory for LLM assistants

This file is the single source of rules and context for any LLM (Claude,
GPT/Codex, Gemini, Copilot, …) working on this repository. Read it **before**
doing anything. Keep it current: when a fact here changes, update the file in
the same change, and add a line to the log at the end. `AGENTS.md`,
`CLAUDE.md` and `CODEX.md` only point here.

The user writes in Portuguese (Brazil); answer in the user's language. Code,
comments, commit messages and documentation are written in **English**.

---

## 1. What this project is

**NR Engine** (`nrengine`) is a from-scratch reimplementation engine, written
in portable C99, that runs the PlayStation game **NASCAR Rumble** (NTSC-U,
`SLUS-01068`, executable SHA-1 `2726ac3e6f3d756f78982f7c66e507fc3aaf7aff`) on
Windows and Linux from the **user's own disc image**.

- It contains a PlayStation execution core (MIPS R3000A interpreter, GTE, GPU,
  SPU, MDEC, DMA, timers, CD-ROM with CD-DA/XA, SIO) and a high-level
  reimplementation of the PlayStation kernel (no BIOS).
- On top of it: native reimplementations of game routines (verified against
  the original), enhanced renderers (OpenGL, Vulkan, Direct3D 9/10/11/12, software
  high-resolution, PGXP, post-processing), an SDL2/SDL3 frontend, a launcher
  with localisation, translation/file mods, generic USB controller support,
  crash/error reports, and Debian packaging.
- Programs: `nrlauncher` (start here), `nrengine` (window, started by the
  launcher), `nrengine_headless` (tests/diagnostics), `nrtool` (disc tools),
  `nrtests` and the other `nr_*` test programs.
- Version: `0.0.6-alpha` (alpha); `0.0.5-alpha` is a tag on `main`. See `CHANGELOG.md` and `docs/STATUS.md`.

## 2. Assets are never distributed

No game asset is ever committed, packaged, uploaded, pasted into an issue or
generated from the user's copy for distribution: textures, models, sounds,
music, videos, texts, fonts, executables, file contents, extracted data,
screenshots of game content, memory cards, save states, RAM/VRAM dumps.
Tools that extract data (`nrtool lsc`, `swvr-wav`, `export-text`, `--ram-at`,
`--save-state-at`, …) write only where the user asks, for personal use.
Translation mods ship **only text written for this project** (see
`docs/MODS.md`). `scripts/check_package.py` must pass on every package.
Identification metadata (file names, sizes, CRC32, SHA-1, routine signatures
as CRC32 of code ranges, golden VRAM CRCs) is allowed; it cannot rebuild
content. No translation of the game's code is kept: on 2026-12-22
`geometry_paths.c` and `race.c` were removed and replaced by stubs in the
history; their routines run through the instruction-level models. Details:
`docs/LEGAL.md`.

## 3. One branch per LLM; never touch another LLM's work

- Every LLM works on **its own branch**, named after it and the topic, for
  example `claude-fixes`, `claude/<topic>`, `codex/<topic>`, `gemini/<topic>`.
- Never commit to, rebase, merge, reset, force-push or delete another LLM's
  branch, and never edit its uncommitted files in a shared checkout, **unless
  the user explicitly asks for it**. Prefer a separate worktree.
- Merges into `main` and pull requests are made only when the user asks.
- When you find a problem in another LLM's work, report it to the user; do
  not fix it on that branch on your own.

### Commit and push privacy

Use a neutral agent identity or the project owner's GitHub noreply address.
Check author, committer, tagger, trailers and file changes before pushing.
Keep personal addresses, machine names and local profile paths private.
The local pre-push check is shared by this repository's worktrees. A new
clone needs its own protection. After a history rewrite, start from the
updated remote refs to avoid restoring the old identities.

## 4. The user has the final word

An LLM may analyse, explain and **suggest**. It must not take decisions that
change the project — code behaviour, file layout, dependencies, versions,
licences, CI, releases, tags, repository settings, deleting files — without
the user's explicit consent. When there is any doubt or more than one
reasonable reading of a request, **ask first** and wait for the answer.
Actions outside the repository (pushing, tags, releases, issues, settings)
always need explicit approval for that specific action.

## 5. Warnings are errors in development; reports in final builds

- **Development builds treat every compiler warning as an error.** Use
  `-DNR_WERROR=ON` (the CI, `scripts/build.sh` and `scripts/build_windows.bat`
  do this). Never silence a warning with a pragma or a flag to make a build
  pass: fix the code. New warnings introduced by a change are bugs of that
  change.
- **Final builds** (packages, user builds) keep the CMake default
  `NR_WERROR=OFF`, so a newer compiler cannot stop a user's build.
- **Final builds report problems:** every program installs a crash handler
  (`src/common/crash.c`). A crash writes `<program>-crash-<time>.txt` in the
  user folder (version, commit, system, cause, last log lines) and errors are
  summarised at the end of `nrengine.log`. Both tell the user **which
  repository to report to and how to open an issue**. The address comes from
  the `origin` remote of the checkout that was built (a fork reports to the
  fork) or from `-DNR_ISSUES_URL=...`. Keep this working when changing the
  logging or the entry points.

## 6. The original ROM / disc image is never distributed

The game disc (`.bin/.cue/.iso/.chd/…`, any track) and the executable
`SLUS_010.68` are never committed, packaged, uploaded or shared, not even
partially or for tests. The user supplies their own legal copy locally
(launcher, `gamedata/`, or `NR_DISC` for the game tests). Never copy the
user's image into the repository, a build folder that is packaged, a CI job
or an issue. `.gitignore` already blocks the usual extensions; do not weaken
it.

## 7. No PlayStation BIOS is distributed (and none is needed)

The engine does **not** use a PlayStation BIOS: the kernel is reimplemented
at high level (`src/psx/hle_bios.c`) from public documentation. A Sony BIOS
(`SCPH*.bin` or any dump) must never be committed, packaged, downloaded by a
script, requested from the user or loaded by new code. If a future feature
seems to need one, stop and ask the user.

---

## Working facts

- **Build (development, Windows):** MSYS2 UCRT64 (GCC 16, SDL3):
  `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DNR_WERROR=ON -DNR_SDL_VERSION=3 -DNR_REQUIRE_SDL=ON`
  then `cmake --build build` and `ctest --test-dir build`.
  Linux: `scripts/build.sh Debug`. Details: `docs/BUILD.md`.
- **One build folder (the user, 2026-12-29):** `build/`, and no other: never
  create `build-something`, here or outside the repository. Another compiler,
  type or option (Debug, MSVC, AddressSanitizer, test hooks) goes into the same
  folder, one after the other, with `cmake --fresh`. The build the user plays
  with has one folder too, `dist/NR-Engine`: refresh it in place, without a
  version or date in its name, and keep the user's files in it
  (`nrengine.ini`, memory cards, `gamedata/`, `mods/`, `screenshots/`, logs).
- **Game tests:** set `NR_DISC` to the user's `.cue`; the `[game data]` group
  must reproduce the golden VRAM CRCs in `tests/golden_slus01068.txt`
  (`boot400=9B2E1255`, `race5600=6FA475B2`, `race2p_early5600=EB4EC43C`,
  `race2p_late5600=B35925F2`). It takes about 13 minutes within the load limit below. With
  `NR_TEST_GEOMETRY=1` it also enforces the native progress ceilings in
  `tests/test_main.c`; lower them when a validated conversion improves them.
- **CI:** `.github/workflows/security.yml` — unit (Linux/Windows), windows-gui
  (MSYS2 SDL3 + D3D), sanitizers (ASan/UBSan), CodeQL `security-and-quality`
  (not uploaded: the repository's CodeQL default setup owns the Security tab).
- **Load limit (the user, 2026-12-28):** on the user's computer no build and no
  test may take more than 25% of the CPU, and no test more than 25% of the
  graphics card, also in debug mode: heat can damage the hardware. It counts
  for everything running at once. `scripts/limit.py` runs any command within
  it; `nrtests` and `nr_render_check` keep to it by themselves
  (docs/TESTS.md). While the user works, tests must not open windows: compare
  the renderers with `nr_render_check`. Both ran for the first time on
  2026-12-28: peaks of 25% (processor) and 21% (graphics card), times in
  docs/TESTS.md, "Measured". Reading a video counts too: decode it on the
  processor, the card's decoder goes to 100%.
- **Pictures in the repository:** after changing one, review it and update its
  SHA-256 in `scripts/check_package.py`, then run that script.
- **Line endings:** sources are CRLF in the working copy on Windows; keep
  the existing style of each file.
- **Documentation map:** `README.md` → `docs/` (`STATUS.md` is the current
  state, `ARCHITECTURE.md`, `BUILD.md`, `CONFIG.md`, `AUDIO.md`, `RAM_MAP.md`,
  `FORMATS.md`, …) and `CHANGELOG.md`. How the game works inside, identifier by
  identifier: `VEHICLES.md`, `TRACKS.md`, `SPEECH.md`, `TROPHIES.md`,
  `SAVES.md`, `TEXTS.md`, `TEXTURES.md`.
- **No recompilation of the executable in the repository:** translating,
  decompiling or recompiling `SLUS_010.68` makes a derived work; never
  propose committing one. Native code is written from behaviour and checked
  bit for bit; a recompilation could only be generated locally from the
  user's disc, never committed, and only if the user decides so. See
  README "[Why is there still a MIPS interpreter?](README.md#why-is-there-still-a-mips-interpreter)".
- **Known limits:** see `docs/STATUS.md` ("Known differences"). A possible
  serious bug in `--verify-natives` (stall from a frame-5000 snapshot) is
  recorded as item 00 of "Pending"; it is to be investigated later.
- **MSVC `LNK1235` (corrupt COFF symbol table in `nrcore.lib`):** seen twice
  after incremental builds, cause unknown. If it happens again, keep a copy
  of the broken lib and inspect it (`lib /list`, `dumpbin /headers`) to find
  the bad member before changing the build; deleting
  `build/Debug/nrcore.lib` and building again works around it.
  Third occurrence (2026-12-22, both MSVC trees, 2 of 9 test programs): the
  lib copied right after the failed build lists all 63 members (`lib -list`)
  and `dumpbin -headers` reads them all; building again **without**
  deleting it linked and CTest passed. So the file was not corrupt: the two
  links most likely read it while MSBuild was still writing it (parallel
  projects). Copies kept outside the repository. Fourth occurrence
  (2026-12-22, `build-msvc`, 4 programs, the first MSVC build after the
  audio thread change): the same picture (63 members, headers and linker
  members readable, a second build links). Since 2026-12-22 the
  development PC's antivirus no longer scans the repository's folder (the
  user's decision): a new occurrence rules the antivirus out. Fifth
  occurrence (2026-12-23, both MSVC trees, with the folder excluded): the
  antivirus is ruled out; a second build links and CTest passes (9/9 in
  both). The parallel-build race is the remaining explanation. Sixth
  (2026-12-23, both trees, 4–5 programs each): same; the second build
  links and CTest passes.
- **DLSS and FSR 2/3/4 (working since 2026-12-28, `claude-features-v4`):**
  Direct3D 12 and Vulkan (`src/platform/upscalers.c`, rules in
  `src/render/upscale.c`). The SDKs stay outside the repository (`NR_DLSS`,
  `NR_FFX`) and the player supplies `nvngx_dlss.dll`,
  `amd_fidelityfx_upscaler_dx12.dll` and `amd_fidelityfx_upscaler_vk.dll`;
  never commit or package them. Tested on an RTX 3060: DLSS, FSR 2 and FSR 3. Never tested: FSR 4, other cards. Frame
  generation is not implemented. Say so; do not write that all of it was
  tested.
- **AMD FSR 1.0 and CAS (working since 2026-12-22, `claude-features`):** the
  AMD reference code (FidelityFX-FSR, FidelityFX-CAS repositories, MIT) is
  never committed; builds with `-DNR_FSR=ON -DNR_FSR_SDK_DIR=<folder>` and
  `-DNR_CAS=ON -DNR_CAS_SDK_DIR=<folder>` embed it in
  `<build>/generated/nr_ffx_src.c` (never commit). Without them the options
  are logged and ignored. Passes: `src/render/ffx.h`; glue in the renderers'
  shader headers; `scripts/gen_d3d10.py` regenerates `vb_d3d10.c` after any
  change to `vb_d3d11.c`. With them or an upscaler
  the HUD is drawn apart (`docs/GRAPHICS.md`, "The HUD apart from the 3D").
- **CHD, asset packs, cheats, RAM map (2026-12-22, `claude-features`):**
  CHD v5 is read by our own decoders (`src/disc/chd*.c`,
  `src/common/inflate.c`); never add a library for it. Test CHDs made from
  the user's disc stay outside the repository (`*.chd` is ignored; only the
  synthetic `tests/data/chd_synth.chd` is committed, allowed by SHA-256 in
  `scripts/check_package.py`). Asset packs: `src/render/texrep.c` (textures,
  atlas bound as `t1`/sampler 1 in every GPU renderer, primitive mode 3) and
  `src/mods/assets.c` (sounds via the SPU `sound_lookup` hook, `.AV` streams
  re-encoded and served as overlay files). Dumped assets come from the
  user's disc: never commit them. RAM addresses: `src/app/gamestate.h` and
  `docs/RAM_MAP.md`; add an address only after checking it on this engine.
  RecompOne and nascar-rumble-modsdk gave ideas and notes only: never copy
  their code (credited in README and THIRD_PARTY_NOTICES).
- **3D audio (2026-12-22, `claude-features`):** `src/audio/` (own engine) and
  `src/audio/steamaudio.c` (Valve Steam Audio, Apache-2.0, optional: SDK
  outside the repository, `-DNR_STEAMAUDIO=ON`, phonon.dll loaded at run
  time; the user chose this). The SPU's output path (`spu_render_*`) must
  never change the emulation (voices, capture buffers, reverb memory). The
  defaults of `[audio]` keep the old stereo path. Option D of the audio plan
  (AI super-resolution) was skipped by the user for now. RAM addresses of
  cars, cameras and sound records are in `docs/RAM_MAP.md`; the track mesh
  (`TSEG`) in `docs/FORMATS.md`.

- **Replays and scene effects (2026-12-30, `claude-features-v5`):** a replay
  goes through every camera and prize, so it is the quickest test of the scene
  effects. Compare each picture with the console's own (`gpu_get_display`) of
  the same field: what flashes in ours for one picture and not in the console's
  is a fault. The prize a player holds can be set at `+0x338` of its racer
  record, found with `nr_gamestate_racer` (docs/RAM_MAP.md). Smoke, fire and the tornado are placed by distance, what
  belongs to a car by drawing order (docs/GRAPHICS.md, "The 3D built again").
  Where an improvement on the console is wanted (the solid body of the tornado,
  nothing seen through walls) the user calls it quality of life of the new
  engine: say so in CHANGELOG.md.

- **Save states (2027-01-01, `claude-features-v9`):** `src/app/savestate.c` (files),
  `src/ui/ui.c` (dialogs, with the launcher's `l10n.c`, `ltext.c`, `lfont.c`),
  `main_sdl.c`. They never hold or replace a memory card (the user's rule).
  A change to what a snapshot holds that sizes and places do not show, or to the
  kernel stubs in RAM, raises `ST_VERSION` in `src/psx/psx.c`. New dialog texts go
  into `l10n.h` and every language table.
- **The thread that draws (2027-01-02, `claude-features-v9`):** `src/platform/drawer.c`
  runs `nr_app_scene`, `execute` and `present` while the next field is emulated. What they use
  may not be touched by the emulation or the front end without `nr_drawer_wait` (or
  `nr_drawer_close` before the settings change). New code of that part reads the game
  from the `ram` and `vram` it is given, never from `a->p`. Check a change with both
  ways: the pictures must be equal with `scene.baked_light = 0`.
- **Translations of the game (the user, 2027-01-01):** a mod that would infringe a
  law does not go into the repository. Publishing a full translation would infringe
  (docs/LEGAL.md, "Translations of the game"), so the user's own one into Brazilian
  Portuguese stays outside; never commit or package it or what builds it.

## Pending development: graphics (2027-01-02)

Nine improvements taken from a comparison with Unreal Engine 5, recorded at the
user's request. **None is started; begin one only when the user asks for it.**
They are numbered by expected gain. Gain and effort are estimates from reading the code and
`docs/GRAPHICS.md`, not measurements. Suggested order of work: 2, 3, 1. When
one is done, take it off this list and bring the table "Techniques and their
state" of `docs/GRAPHICS.md` up to date.

1. **Motion interpolation** (effort: high). The game makes 20 to 30 pictures a
   second. Draw pictures in between from the positions of the camera, cars and
   objects, for 60/120 Hz without touching the physics. Costs: about one
   picture of the game (33 to 50 ms) of delay in the controls, and more work
   for the graphics card. The HUD and the game's 2D effects keep their pace.
   This is not the vendors' frame generation (docs/GRAPHICS.md, "Not done").
2. **Temporal denoiser for the rays** (medium). `rtsun` and `rtlight` use 1 to
   5 rays per pixel and only a spatial blur of their own; what adds up over
   time is the TAA or the upscaler at the end. Keep a history per effect, for
   less noise with fewer rays.
3. **Local lights** (medium): headlights, brake lights, street lamps. The light
   pass knows only the sun, the sky and one bounce. The models give the
   vertices of their lamps (`nr_game_model.lamp`).
4. **Normal and roughness maps in texture packs** (medium). Today relief comes
   from the brightness of the texture and roughness from the kind of surface.
   Needs new art, never derived from the game's for distribution (rule 2).
5. **Track geometry on the graphics card** (high). `scene_geom.c` builds it
   again on the processor for every picture (3.7 ms with `ultra`).
6. **HDR output** (low to medium): HDR10 or scRGB. The swap chains are 8 bits
   per channel, while the scene is already in linear light.
7. **Soft, lit particles** (medium): smoke and fire are the game's own sprites;
   fade them where they meet the ground and let the smoke take light.
8. **Pipeline cache** (low): Vulkan passes no `VkPipelineCache` and Direct3D 12
   no cached pipelines. Shortens the start only, not the time per picture.
9. **Async compute** (high): the passes are pixel shaders. Vulkan and
   Direct3D 12 only.

Assessed and left out: virtual geometry, mesh shaders and virtual textures
(some 16,000 triangles per picture), virtual shadow maps (the cascades and the
rays cover them). A port to Unreal Engine was discussed on the same day and not
asked for.

## Pending tests and corrections: performance (2027-01-02)

Ten techniques the user wants tested, and corrected where that is possible.
**None is started; begin one only when the user asks for it.**

Rules for all of them:

- **The player chooses (the user's rule):** every change comes in as quality of
  life, an option that is off until the player ticks it, in the launcher with its text
  in English and Portuguese and a line in docs/CONFIG.md. What the engine does today
  without an option stays as it is; the option covers what is added.
- Only the engine's own work can change. What the game's code does in the
  emulated machine (its objects, its collisions) stays, or the golden
  checksums and the physics change.
- Measure before and after, within the load limit, and keep the change only if
  it gains something. The renderers must still agree (`nr_render_check`).

"Today" was read from the code on 2027-01-02, not measured. Start with 10: it
says which of the others are worth it. Then 2, 7 and 8, which all concern texture packs.

1. **Object pooling.** Today: most buffers grow and are kept, built models are
   cached, tyre marks use a fixed list. Test: count the allocations per picture
   in a race. Correct: `scenefx.c` still allocates while it draws, in two
   places (`draw_scene_buffer`, `keep_order`). Small gain expected.
2. **Sprite atlas.** Today: the console's VRAM is one texture already, and packs
   go into one atlas of 4096×4096 (`texrep.c`) that only fills up; when full,
   the rest of the pack is skipped with a warning. Test: a large pack over several
   races. Correct: tighter packing, more pages, or giving up pictures no longer used.
3. **Frustum culling.** Today: done for stretches of track (`stretch_seen`) and for
   the console's commands (`outside` in `gpu_replay.c`). Test: triangles sent
   against triangles seen, also for grass, marks, models and what throws
   shadows. Correct: what is missing there; things hidden behind others are not left out.
4. **LOD.** Today: four texture sizes, curves split by their error on the
   screen, less detail above 26,000 triangles; cars always use their most
   detailed model, on purpose. Test: cost of distant cars and jumps between
   levels. Correct: simpler distant cars as an option; they must keep their
   wheels (fault of 2027-01-02).
5. **Batching.** Today: done (674 to 390 draw calls per picture in a race,
   without effects). Test: count again with the scene effects on, and what
   breaks a batch (clip area, blending). Correct: what the count shows.
6. **GPU instancing.** Today: none, every draw is a single copy. Test: how much
   grass, wheels and repeated objects cost the processor. Correct: instances for
   those; Direct3D 9 may stay without. Goes together with item 5 of the graphics list.
7. **Texture compression.** Today: none; the atlas of a pack takes 64 MB on the card
   and its pictures stay in RAM too. Test: memory and quality with BC7, or BC3
   on older APIs. Correct: packs only, never the console's VRAM (palettes, exact
   texels). The alpha of a pack says transparent (0), opaque (255) or blended
   (the rest): compression must not move a texel from one to another.
8. **Lazy loading.** Today: a pack's picture is read when the game first uses
   it, but on the emulation's thread; sounds are read, and music encoded again,
   when the mod loads. Test: stutter at the first use, and the time to start with a large pack.
   Correct: read on another thread and show the original until it is ready.
9. **Spatial partitioning.** Today: a grid for the height of the ground
   (`scene_geom.c`), trees of boxes for the rays of picture and sound. Test:
   time spent on searches in the engine's own code. Correct: only those; the
   collisions between cars and with walls are the game's.
10. **Profiling.** Today: `NR_GPU_TIME=1` (card, by kind of work), `--profile-pc`,
    `--profile-race`, the load of the card, the FPS counter. Missing: one view
    of processor, card and memory together. Correct: an optional overlay with the time of
    emulation, geometry, drawing and card, and the memory in use.

## Native progress reports

For the 5,600-frame race, use the local, ignored reference in
`build/re_analysis/baseline_metrics.json` with `scripts/race_metrics.py`.
Report cumulative MIPS reduction, remaining MIPS and the refusal rate.
Keep the zero-override comparison separate from the golden stock comparison
when their CRCs differ. Include the top 20 PCs and Ghidra coverage. These
numbers describe this input script only. Keep profiles and maps out of Git.

For private strict race builds, follow docs/FORMATS.md and pass the matching
capture to race_metrics.py with --aot-reference. Report compiled operations
separately from interpreted instructions. Never distribute translated blocks,
maps or binaries containing them.

For manual-conversion milestones, compare compiled steps plus interpreted
instructions with the matched golden stock count. Keep the zero-override
comparison separate. See docs/FORMATS.md for NR_AUDIT and --strict-manual.
Keep both the original before_pad reports and the current reports local.

### Last measured checkpoint

See [STATUS.md](docs/STATUS.md#native-race-checkpoint). Current values
(2026-12-28, `claude-features-v4`, unchanged on 2026-12-30): stock
1,388,687,332 interpreted instructions, trials 110,964,610 (92.0% fewer),
0 refused calls, `race5600=6FA475B2` for both;
the former `race.c` and `geometry_paths.c` routines run through the models
(`MODEL_ONLY` in `scripts/gen_steps.py`), about 8 % slower with trials.
History: on 2026-12-17 at `a34f8af` the private AOT run used 208,932,919
operations (84.98% manual reduction, 9.66% refusals). Recheck after
changes to the core. Preserve the original baseline and use fresh outputs.
Two scripted split-screen runs have separate observations. Keep C99
through validation of a complete story-mode playthrough.

Since 2026-12-19 the game data tests hold both split-screen checksums, and
`NR_TEST_GEOMETRY=1` fails when interpreted instructions or refused native
calls exceed the ceilings in `tests/test_main.c`. Lower those ceilings in
the same change as a validated conversion. A one-lap race to the results
ran with 76.3% fewer interpreted instructions and identical frames. The
native routines need the CPU at x1: at x4 they declined 97.8% of calls.
For player tests, build with `NR_NATIVE_TEST_BUILD=ON` (docs/BUILD.md).

Since 2026-12-21 (`claude-fixes-5`, merged as `89266c5`) `cpu_run` ends a slice at an
event scheduled during it, and native routines that touch only memory run
across events that `psx_native_horizon` allows; device readers list their
events in `psx_override.watch`. Instruction-level models
(`src/native/step*.c`, docs/NATIVE.md) continue every declined call in C:
0 refusals in all test scripts, stock and trials still agree. They are
decoded at run time from the user's game; the repository keeps only the
covered ranges (addresses, CRC32). Recompute them with `scripts/gen_steps.py`
after changing native routines and check with `nr_step_check`; the ceilings
in `tests/test_main.c` expect 0 refused calls.

## Update log

Add one line per change to this file: date (YYYY-MM-DD), who, what.

- 2026-12-15 — Claude (branch `claude-fixes`) — created with the user's seven rules.
- 2026-12-15 — Claude (branch `claude-fixes`) — added the prepared graphics features and the SDK rule.
- 2026-12-16 — Codex (GPT-Astra-Features) — recorded the local race profiling workflow.
- 2026-12-17 — Codex (GPT-Astra-Features) — documented private race translation and verification.
- 2026-12-17 — Codex (GPT-Astra-Features) — added paired AOT audit and serial poll validation.
- 2026-12-17 — Codex (GPT-Astra-Features) — recorded seven partial race paths and the unmapped-site audit. Keep C99 until a complete story-mode playthrough is validated.
- 2026-12-17 — Codex (GPT-Astra-Features) — documented and tested bounded CD and serial dispatch during interrupted native calls.
- 2026-12-17 — Codex (GPT-Astra-Features-v2) — linked the measured manual conversion, refusal and split-screen results.
- 2026-12-17 — Codex (GPT-Astra-Features-v2) — added the Codex entry point for shared instructions.
- 2026-12-17 — Codex (GPT-Astra-Features-v2) — recorded identity safeguards and refreshed commit references.
- 2026-12-19 — Claude (claude-fixes-5) — recorded the regression ceilings, the x1 CPU rule for native routines and the player test build.
- 2026-12-21 — Claude (claude-fixes-5) — recorded the exact event dispatch, the new golden values and the event horizon for native routines.
- 2026-12-21 — Claude (claude-fixes-5) — recorded the instruction-level models and the zero-refusal ceilings.
- 2026-12-21 — Claude (main) — refreshed the checkpoint after the claude-fixes-5 merge (89266c5).
- 2026-12-21 — Claude (claude-fixes-6) — set the version to 0.0.5-alpha.
- 2026-12-22 — Claude (claude-fixes-6) — PGXP and widescreen complete (cache, CPU tracking, frame sorting, view tests).
- 2026-12-22 — Claude (claude-fixes-6) — signatures are CRC32 only; geometry_paths.c removed (models run those routines); verify-natives bug and LNK1235 procedure recorded.
- 2026-12-22 — Claude (claude-fixes-6) — race.c removed; history rewritten (geometry_paths.c and race.c replaced by stubs in every commit, all branches including GPT's); cited hashes updated.
- 2026-12-22 — Claude (main) — merged claude-fixes-6 (`21aac88`) and refreshed every document.
- 2026-12-22 — Claude (claude-features) — AMD FSR 1.0 and CAS working on the GPU renderers (AMD code embedded at build time, never committed).
- 2026-12-22 — Claude (claude-features) — Direct3D 9 PGXP fix (SM3 per-primitive attributes rounded in ps_prim).
- 2026-12-22 — Claude (claude-features) — CHD v5 reader, asset packs (textures, sounds, music/speech), cheats, verified RAM map and telemetry, Cpag/Ctrk/roster formats; RecompOne and nascar-rumble-modsdk credited (ideas only, no code copied).
- 2026-12-22 — Claude (claude-features) — 3D audio with ray tracing (own engine and optional Steam Audio), launcher Audio tab, RAM map of cars/cameras/sound, TSEG track mesh decoded.
- 2026-12-22 — Claude (claude-features) — documents refreshed; claude-features merged into main; Claude's next branch is claude-features-v2.
- 2026-12-22 — Claude (claude-features-v2) — README section on why a MIPS interpreter remains; working fact against recompiling the executable in the repository.
- 2026-12-23 — Claude (claude-features-v2) — widescreen fixes from the user's video, test build that hides unfinished features, `--verify-natives` with the trials fixed, SPU reverb FIR, mask bit on the GPU renderers, DMA CPU halt tried and reverted, P1 race position, TTEX texture regions and audio materials, launcher captures (Advanced tab left out: machine data).
- 2026-12-23 — Claude (claude-features-v2) — AMD FSR 1.0 / CAS audit: passes in AMD's order (colour before, screen effects after), RCAS noise detection and a noise floor for the console's dither; A/B numbers in docs/GRAPHICS.md; every Markdown file refreshed.
- 2026-12-23 — Claude (claude-features-v2) — MSAA on the five GPU renderers and FXAA (own implementation) on every renderer; the other anti-aliasing methods assessed in docs/GRAPHICS.md.
- 2026-12-27 — Claude (claude-features-v3) — scene effects on the GPU renderers (docs/GRAPHICS.md, "Scene effects"), anisotropic filtering, dynamic resolution; after a change to scenefx.fx run scripts/gen_scenefx.py. The 3D built again from RAM (src/app/scene_geom.c; layout in docs/FORMATS.md, "In memory"), probe, ray tracing in pixel shaders, models in asset packs; race objects are found through the list at 800B5B08, never at a fixed address.
- 2026-12-28 — Claude (claude-features-v3) — DXR on Direct3D 12 (`rt_dxr`); after a change to scenefx.fx run scripts/gen_scenefx.py, build, then scripts/gen_dxr.py. Load limit of 25% for builds and tests added to the working facts.
- 2026-12-28 — Claude (claude-features-v3) — full test run after DXR (3,139 ok with the disc, renderers compared in 15 scenes); measured times and loads recorded, every document refreshed.
- 2026-12-28 — Claude (claude-features-v3) — merged into main at the user's request; Claude's next branch is claude-features-v4.
- 2026-12-28 — Claude (claude-features-v4) — 3D sound with two listeners in split screen: the pan byte of the game's voice records (`+0x06`) says which player a voice is for (docs/RAM_MAP.md).
- 2026-12-28 — Claude (claude-features-v4) — limits of the processor and the graphics card for players (docs/GRAPHICS.md, "Limit of the graphics card"); explanations of every option in the launcher: a new option needs its `S_H_*` and, per choice, `S_C_*` text in English and Portuguese, checked with `NRLAUNCHER_TEST_AUDIT=1`.
- 2026-12-28 — Claude (claude-features-v4) — jumping logo on the selection screens fixed from the user's recording (docs/STATUS.md, item 000): menus with a model are 4:3, and the PGXP CPU tracking no longer takes counters and 2D corners for vertices.
- 2026-12-28 — Claude (claude-features-v4) — DLSS and FSR 2/3/4 on Direct3D 12 with the player's library, the HUD drawn apart from the 3D on the five GPU renderers (docs/GRAPHICS.md), closeness cases for `nr_render_check` (tests/upscale_cases.txt).
- 2026-12-28 — Claude (claude-features-v4) — the cars and their collisions: read, documented (docs/NATIVE.md, "The cars"), run through the instruction-level models (`MODEL_ONLY`), and `engine.physics_parts` for shorter parts. Not written again in C: that code is the game's tuning, and a line-by-line copy is ruled out by docs/LEGAL.md.
- 2026-12-28 — Claude (claude-features-v4) — Vulkan renderer (`src/platform/vulkan/`, docs/GRAPHICS.md, "Vulkan"). After a change to `gl_shaders.h` or `scenefx.fx`: gen_scenefx.py, build, gen_spirv.py, gen_dxr.py; an `#ifdef F_...` in scenefx.fx must also be right as an `if` block. Linux only prepared (`scripts/test_linux.sh`, `scripts/test_linux_docker.sh`): the user runs a test phase for it later.
- 2026-12-28 — Claude (claude-features-v4) — merged into main at the user's request; Claude's next branch is claude-features-v5.
- 2026-12-29 — Claude (claude-features-v5) — old build folders removed at the user's request; one build folder, `build/`, for every script, and one folder for the user's build, `dist/NR-Engine` ("One build folder" above).
- 2026-12-30 — Claude (claude-features-v5) — faults seen in the user's six recordings of replays fixed (CHANGELOG.md); how to test the scene effects with a replay added to the working facts.
- 2026-12-30 — Claude (claude-features-v5) — tornado and smoke by distance and over the lit picture; PGXP: halves out of step, the vertex read last, shared corners (docs/GRAPHICS.md, "PGXP").
- 2026-12-30 — Claude (claude-features-v5) — every document brought up to date; merged into main at the user's request; Claude's next branch is claude-features-v6.
- 2026-12-31 — Claude (claude-features-v6) — survey of the executable with Ghidra: docs/VEHICLES.md, TRACKS.md, SPEECH.md, TROPHIES.md, SAVES.md and TEXTS.md hold every identifier of vehicles, tracks, narrator, cups, saves and texts. Describe texts and lines there in our own words, never quote them. Laps, places and prizes of all racers are in the records listed at `800B12C0`: reach them with `nr_gamestate_racer`, never at a fixed address.
- 2026-12-31 — Claude (claude-features-v6) — `src/native/extras.c`: the unused truck and the narrator's unused lines as quality of life, off by default; telemetry, cheats and `nrtool cars` corrected. New options of this kind go to the launcher's Advanced tab (first column full now) with their text in English and Portuguese.
- 2026-12-31 — Claude (claude-features-v6) — every document checked against the code and brought up to date; merged into main at the user's request; Claude's next branch is claude-features-v7, for the lost truck as a vehicle of its own (docs/STATUS.md, item 11).
- 2026-12-31 — Claude (claude-features-v7) — the lost truck is called Jay Sauter, the user's choice: the project's identification, not a name of the game (docs/VEHICLES.md, with what is known of why it was hidden; only the facts there are certain). The option keeps its name, `game.lost_truck`.
- 2026-12-31 — Claude (claude-features-v7) — every mode played to its end by a program (docs/STATUS.md, "Game modes") and five runs of `nrtests` that end races, cups and unlocks. To take the game anywhere in a test use `tests/play.c`: it goes by the menus and the state of the game, never by fixed frames. The questions before saving have No chosen: answer them.
- 2026-12-31 — Claude (claude-features-v7) — merged into main at the user's request, with the user's own edit of the README's list of documents; Claude's next branch is claude-features-v8.
- 2026-12-31 — Claude (claude-features-v8) — at the user's word: tag `0.0.5-alpha` on main (61fc9d8, no release) and version 0.0.6-alpha. The number is in `CMakeLists.txt`, `scripts/validate_gcc.py`, README.md, docs/STATUS.md and here.
- 2027-01-01 — Claude (claude-features-v8) — `scripts/ref_compare.py` with `build/nr_gdb` runs this engine in step with DuckStation (the user's own copy and BIOS, started with a data folder of its own): use it after any change to the CPU, GTE, kernel, controller port or natives. It found that our kernel stubs made the game's card patch overwrite the game: whatever a stub contains, the game may read it as an address.
- 2027-01-01 — Claude (claude-features-v8) — DualShock in `src/psx/sio.c`; the game does read sticks and drives motors (the documents said otherwise). What each button does in a race is in docs/CONTROLLERS.md, checked by the run `controls`.
- 2027-01-01 — Claude (claude-features-v8) — Linux test phase done in containers (docs/TESTS.md, "Linux"): `scripts/test_linux_docker.sh`, `scripts/build_deb_docker.sh`, `scripts/test_deb_docker.sh`. Open: a real card on Linux, real controllers, Windows 11, a real console.
- 2027-01-01 — Claude (claude-features-v8) — picture compared with DuckStation at the user's request (docs/GRAPHICS.md, "Compared with DuckStation"; `scripts/picture_compare.py`). Texture filter `edges` (src/render/edgefilter.h, gl_shaders.h, d3d_shaders.h: keep the three alike), `sprite_filter`, `film_smoothing`, `scaling = lanczos`, `crt` written again. DuckStation's sources are CC-BY-NC-ND and PolyForm Strict: look at its pictures and name its features, never take or rewrite its code.
- 2027-01-01 — Claude (claude-features-v8) — merged into main at the user's request; Claude's next branch is claude-features-v9.
- 2027-01-01 — Claude (claude-features-v9) — save states with slots, automatic one and the question at the start; docs/TEXTURES.md (every texture, Ghidra 12.2); full translations of the game ruled out of the repository (docs/LEGAL.md), refused by check_package.py.
- 2027-01-02 — Claude (claude-features-v9) — faults seen with the user's settings: wheels of distant cars, mirror in widescreen, shadows that came and went on the curved ground (`nr_xvtx.rise`, carried beside the class in the scene buffer), and the picture drawn on a thread of its own (docs/GRAPHICS.md).
- 2027-01-02 — Claude (claude-features-v9) — nine graphics improvements recorded as pending at the user's request ("Pending development: graphics"); none started.
- 2027-01-02 — Claude (claude-features-v9) — ten performance techniques recorded for tests and corrections at the user's request, all as options the player ticks ("Pending tests and corrections: performance"); none started.
