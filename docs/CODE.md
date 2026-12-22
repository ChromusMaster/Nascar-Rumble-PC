# Code reference

This document describes public functions, types and constants. Short
comments in the sources explain local decisions; rationale and hardware notes
live here and in the documents referenced from each entry. Entries were added
starting with 0.0.4-alpha01; APIs older than that are described in
ARCHITECTURE.md, GRAPHICS.md and NATIVE.md until they are moved here.

## render/gfx.h — picture enhancement settings

### `float nr_gfx_srgb_to_linear(float c)` / `float nr_gfx_linear_to_srgb(float c)`

- Purpose: exact IEC 61966-2-1 sRGB transfer functions.
- Input: one channel; values outside 0..1 are clamped first. Output 0..1.
- Side effects: none. Pure.
- Hardware: none; presentation only. GRAPHICS.md "Tone mapping and grading".

### `float nr_gfx_tonemap_exposure(nr_gfx_tonemap t)`

- Purpose: exposure used by each tone curve (Reinhard 1.0, ACES 1.2, filmic 2.0).
- Output: 1.0 for `GFX_TM_OFF` and unknown values.

### `void nr_gfx_tonemap_pixel(nr_gfx_tonemap t, float rgb[3])`

- Purpose: applies the tone curve to one sRGB pixel in place.
- Method: sRGB → linear, curve on BT.709 luminance, normalised so that
  `curve(e) = 1`, colour scaled by the luminance ratio, scale limited so the
  largest channel stays ≤ 1, linear → sRGB.
- Invariants: black → black, white → white, monotonic on greys, hue of
  in-range colours preserved. `GFX_TM_OFF` leaves the pixel unchanged.
- Kept identical to `tonemap()` in `src/platform/gl_shaders.h` and
  `src/platform/win32/d3d_shaders.h` (SM 3.0 and SM 4.0+).
- Tests: `color` group in `nrtests`. STATUS.md "Emulation fixes recorded".

### `void nr_gfx_fit_gamut(float linear_rgb[3], float luminance)`

- Purpose: brings a linear colour whose largest channel exceeds 1 back into
  range by moving it towards the grey of the given luminance, then clamps
  every channel to 0..1.
- Precondition: `luminance` is the target luminance of the colour (0..1).

### `void nr_gfx_color_grade(float rgb[3], float strength)`

- Purpose: the `colorgrade` effect, also used by `cinematic`.
- Method: linear light; warm white balance (red × (1 + 0.05·k), blue ×
  (1 − 0.06·k)) renormalised to the original luminance; vibrance
  `1 + 0.15·k·(1 − saturation)`; gamut fit towards grey.
- Invariants: strength 0 is the identity; the luminance of the pixel is
  unchanged before the gamut fit.
- Kept identical to `grade_fx()` in the shaders. Tests: `color`.

### `void nr_gfx_grade_pixel(const nr_gfx_settings *s, float rgb[3])`

- Purpose: final adjustment chain of the software path: tone curve, then
  brightness, contrast, saturation and gamma.

### `u64 nr_gfx_render_budget(u64 ram_total, u64 gpu_memory, bool gpu_renderer)`

- Purpose: memory the high-resolution VRAM copies may use.
- Output: half of `gpu_memory` for GPU renderers, a quarter of `ram_total`
  for the software renderer; 0 means unknown.

### `int nr_gfx_memory_scale_limit(u64 budget_bytes, unsigned copies)`

- Purpose: largest per-axis factor F (1..16) such that `copies` copies of
  1024·F × 512·F 32-bit pixels fit in `budget_bytes`.
- Output: 16 when the budget or the number of copies is 0 (unknown).

### `void nr_gfx_set_memory_scale_limit(int max_scale)` / `int nr_gfx_get_memory_scale_limit(void)`

- Purpose: process-wide upper bound applied by `nr_gfx_fit` in addition to the
  renderer's own limit. Clamped to 1..16; default 16.
- Side effects: global state of the render module. Set by the frontend before
  each renderer is initialised. Does not influence console VRAM, so
  determinism is unaffected.

### `const nr_gfx_settings *nr_gfx_fit(const nr_gfx_settings *s, int max_scale, nr_gfx_settings *tmp)`

- Purpose: returns `s`, or a reduced copy in `*tmp`, so that
  `internal_scale × AA grid` fits `min(max_scale, memory limit)` per axis.
  Anti-aliasing is lowered first, then the internal resolution. Logs a
  warning when it reduced anything.
- Tests: `gfx budget`.

## render/pgxp.h — sub-pixel vertex cache

### `nr_pgxp`

- Fields: `e[NR_PGXP_SIZE]` entries `{key, gen, x, y, w}` (key = packed
  screen coordinate as sent to the GPU); current generation `now`; CPU
  shadows `reg[32]` and `half[NR_PGXP_HALVES]`; `render` (PGXP on),
  `widescreen` and its state; statistics `hits`, `misses`, `conflicts`,
  `expired`, `dropped`, `derived`, `tri_full`, `tri_partial`,
  `tri_estimated`, `tri_none`, `ambiguous_resolved`, `overlay`,
  `ws_frames_3d`, `ws_frames_2d`, `ws_hud`, `ws_billboards`.
- `NR_PGXP_SIZE` 524 288 entries (open addressing, `NR_PGXP_PROBE` 64
  probes); `NR_PGXP_MAX_AGE` 4 display flips; `NR_PGXP_CAND` 4 depths per
  pixel.
- `pres[NR_PGXP_PRES]`: low byte of the newest generation stored under each
  hash; a lookup whose byte is not live misses at once. `reach[8]`: largest
  probe distance of each generation's stores; lookups scan only that far.
- Allocated by the app when `pgxp` or `widescreen` is on; shared by the GTE,
  the CPU tracking and the GPU recorder.

### `void nr_pgxp_tick(nr_pgxp *c)` / `void nr_pgxp_frame_done(nr_pgxp *c)`

- Purpose: advance the generation and count how the finished frame was
  shown (widescreen). Called by the GPU on every display flip.

### `void nr_pgxp_store(nr_pgxp *c, u32 key, float x, float y, float w)`

- Purpose: records the unrounded projection of a GTE RTPS/RTPT result, or a
  vertex derived by the CPU.
- Behaviour: the same key with a similar depth (`nr_pgxp_same_depth`: 1 unit
  or 2 %) updates its entry; a different depth adds an entry (counted in
  `conflicts`). A live entry is never replaced while the probe window has
  room; otherwise the oldest is (counted in `dropped`).

### `unsigned nr_pgxp_find(nr_pgxp *c, u32 key, nr_pgxp_vtx out[])` / `nr_pgxp_peek`

- Purpose: the candidates of a key from the most recent generation that
  projected it (up to `NR_PGXP_CAND`). `find` counts hits/misses/expired,
  `peek` does not.

### `bool nr_pgxp_choose(const nr_pgxp_vtx c[3][NR_PGXP_CAND], const unsigned n[3], unsigned pick[3])`

- Purpose: picks one candidate per vertex so the polygon's depths agree best
  (smallest ratio between the largest and smallest depth).

### `bool nr_pgxp_lookup(nr_pgxp *c, u32 key, float *x, float *y, float *w)`

- Purpose: single answer, only when the key has exactly one candidate.
- Invariant: only the enhanced renderers use these values; console VRAM is
  produced from the integer coordinates. Tests: `pgxp`, `pgxp frame`.

## psx/pgxp_cpu.c — derived vertices

### `void pgxp_cpu(psx *p, u32 instr)`

- Purpose: called before each interpreted instruction (and each
  instruction-level native model) that `NR_PGXP_FOLLOWS` selects, while the
  cache exists. Follows precise
  vertices through LW/LH/LHU (lookup by value), MFC2 SXY, shifts,
  ADD/ADDU/SUB/SUBU, OR packing, ADDIU, ANDI 0xFFFF, and adds derived
  vertices to the cache on SW and on the second half of an SH pair.
- Invariant: never changes the machine; a shadow is used only while its
  register still holds the described value.

### `void pgxp_cpu_reset(nr_pgxp *c)`

- Purpose: clears the register and half-word shadows.

## psx/gpu.c — PGXP and widescreen in the recorder

- `pgxp_triangle`: precise positions and depths per polygon (full, partial
  with estimated depth, or none).
- `pgxp_sort_frame` (at every vblank with a recorder): commands after the
  last fully projected polygon are drawn at the game's integer positions;
  in widescreen, decides 3D or 4:3 for the frame
  (`nr_rdisplay.pillarbox`), narrows the HUD around the screen centre and
  billboards (`RF_BILLBOARD`) around their own centre, and sets the GTE
  narrowing (`gte.ws_num`/`ws_den`) for the next frame.
- `nr_video_frame_rect` (`src/platform/video.c`): every presenter uses it to
  show a pillarboxed frame at 4:3.

## platform/sysinfo.h — host hardware

### `nr_sysinfo`

- `ram_total` bytes of physical memory, `cpu_threads` logical processors,
  `gpu_name` UTF-8 adapter name, `gpu_vram` dedicated video memory in bytes
  (0 when unknown).

### `bool nr_sysinfo_query(nr_sysinfo *si)`

- Windows: `GlobalMemoryStatusEx`, `GetSystemInfo`, DXGI 1.1
  (`dxgi.dll` loaded at run time; first hardware adapter). Windows 7 or later.
- Linux: `sysconf` for memory and processors,
  `/sys/class/drm/card*/device/mem_info_vram_total` (amdgpu) for video memory.
- Output: false when the memory size could not be read; the structure is
  always initialised.

### `int nr_sysinfo_scale_limit(const nr_sysinfo *si, bool software_renderer)`

- Purpose: per-axis limit for the renderer type (3 copies for GPU renderers,
  2 for the software renderer). Used by the engine before initialising a
  renderer and by the launcher to restrict the internal resolution and
  anti-aliasing lists.

### `void nr_sysinfo_describe(const nr_sysinfo *si, char *out, size_t n)`

- Purpose: one-line description for the log and the launcher's Advanced tab.

## platform/nr_sdl.h — SDL2/SDL3 adapter

### `const char *nr_sdl_audio_device_name(nr_sdl_audio a)`

- Purpose: name of the physical device behind an opened audio stream (SDL3);
  "system default" with SDL2. Logged when audio starts.

## common/common.h — files

### `long nr_read_file_under(const char *base, const char *rel, u8 **out, size_t limit)`

- Purpose: reads `base/rel` only if `rel` passes `nr_safe_relative_path`, with
  no window between the check and the read.
- POSIX: each component is opened with `openat(O_NOFOLLOW)` from the previous
  directory descriptor; the last one must be a regular file (FIFOs are
  opened non-blocking and refused). Windows: the file is opened first without
  `FILE_SHARE_DELETE` and without following reparse points, then the path is
  checked while it cannot be renamed.
- Output: size and a malloc'd buffer (NUL-terminated), or -1 (`errno` set).
- Used by: mod files and `text.txt` (`mods.c`), launcher catalogs (`l10n.c`).

### `long long nr_file_size(const char *path)` / `long long nr_file_size_fp(FILE *f)`

- Purpose: 64-bit file size (`_ftelli64` / `ftello`); the stream is rewound.
- Output: -1 when the file is missing or cannot be read.

### `bool nr_rename_noreplace(const char *from, const char *to)` / `bool nr_remove(const char *path)`

- Purpose: UTF-8 rename that never replaces an existing file, and UTF-8
  remove. Used for memory-card backups and the previous `nrengine.log.1`.

### `int nr_log_error_count(void)`, `nr_log_ring_count`, `nr_log_ring_line`

- Purpose: number of errors logged, and the last 64 log lines (cut to 200
  characters) for crash reports.

## common/crash.h — crash and error reports

### `void nr_crash_init(const char *program, const char *report_dir)`

- Purpose: installs the crash handler (Windows unhandled-exception filter;
  POSIX SIGSEGV/SIGBUS/SIGFPE/SIGILL/SIGABRT) and prepares the report header.
- Effect on a crash: writes `<program>-crash-<date>.txt` in `report_dir`
  (version, commit, system, cause, last log lines, how to report) and, on
  Windows, shows a message box; then the process ends as before.
- Call it first in every program (`nrengine`, `nrlauncher`,
  `nrengine_headless`).

### `const char *nr_issues_url(void)` / `const char *nr_build_commit(void)`

- Purpose: the report address and commit fixed at configure time (CMake
  `NR_ISSUES_URL` or `git remote get-url origin`, `git rev-parse`).

### `bool nr_crash_write_report(const char *path, const char *cause)`

- Purpose: writes a report with the given cause (used by the handler and by
  `tests/test_regressions.c`).

### `void nr_crash_note_errors(void)`

- Purpose: when errors were logged, appends the reporting instructions to the
  log. Called by `nr_app_shutdown`.

## disc/disc.h — table of contents

### `int nr_disc_track_count(const nr_disc *d)` / `bool nr_disc_track_info(const nr_disc *d, int number, u32 *lba, bool *audio)`

- Purpose: tracks of the image (numbered from 1); `lba` is the track's
  INDEX 01. A `.bin`/`.iso` without a CUE has one data track.

### `int nr_disc_track_at(const nr_disc *d, u32 lba)` / `bool nr_disc_lba_is_audio(const nr_disc *d, u32 lba)`

- Purpose: the track holding a sector, and whether it is CD audio (a
  `PREGAP` belongs to the track that follows).

## psx/psx.h — CD audio and snapshots

### `void cdrom_audio_pop(psx *p, s16 *l, s16 *r)`

- Purpose: next CD audio frame (CD-DA or XA, 44100 Hz) after the drive's
  volume matrix and mute; 0 when the FIFO is empty. Called by the SPU once per
  sample; mixed when SPUCNT bit 0 is set (bit 2: also into the reverb).

### `int cdrom_xa_decode(const u8 *raw, s32 old[2], s32 older[2], s16 *out, bool *stereo, u32 *rate)`

- Purpose: decodes the 18 sound groups of one XA-ADPCM sector (4 or 8 bits,
  mono or stereo, filters 0–3, shift 13–15 treated as 9) into samples
  (interleaved L/R in stereo). Returns samples per channel; `rate` is 37800
  or 18900. Reference: psx-spx "CDROM XA Audio ADPCM Compression".

### `bool spu_state_ext_valid(const void *blob)` / `bool hle_state_blob_valid(const void *blob)`

- Purpose: snapshot checks for the SPU extension and the HLE kernel blobs;
  `psx_state_load` also checks every count/index of the machine state before
  changing anything.

### `void timers_vblank_sync(psx *p)` / `void timers_vblank(psx *p, bool start)`

- Purpose: timer 1 at a vblank edge: count with the old gate state first,
  then reset/reschedule with the new one (`gpu.c`).

## platform/video.h — backend interface

### `bool device_lost` (in `nr_vbackend`)

- Set by `present()` when Direct3D reports the device lost/removed/hung; the
  frontend shuts the renderer down and opens it again (or the next one that
  works).

## render/gpucaps.h — GPU identification

### `void nr_gpu_detect(u32 vendor_id, const char *gpu_name, nr_gpu_caps *out)`

- Purpose: NVIDIA RTX series (20/30/40/50, with GeForce, TITAN, Quadro RTX,
  RTX A, Ada Generation and RTX PRO Blackwell names) and AMD RDNA 4 (Radeon
  RX 9000, Radeon AI PRO R9000) from the PCI vendor and the adapter name.
- Tests: `test_upscale` in `tests/test_regressions.c`.

## render/upscale.h — temporal upscalers and frame generation (preparation)

### `bool nr_upscaler_gpu_ok(...)`, `bool nr_upscaler_renderer_ok(...)`, `bool nr_upscale_mode_ok(...)`, `nr_gfx_frame_gen nr_frame_gen_max(...)`

- Purpose: the rules of the table in GRAPHICS.md (DLSS: RTX, Direct3D 11/12;
  FSR 2/3: any GPU, Direct3D 12; FSR 4: RDNA 4, Direct3D 12; no Native AA for
  FSR 2; frame generation only with Direct3D 12).

### `void nr_upscale_input_size(nr_gfx_upscaler u, nr_gfx_upscale_mode m, int out_w, int out_h, int *in_w, int *in_h)`

- Purpose: render size per mode, with each SDK's published ratios.

### `bool nr_upscale_sanitize(nr_gfx_settings *s, const nr_gpu_caps *gpu, const char *renderer, char *why, size_t n)`

- Purpose: lowers upscaler, mode, model and frame generation to what the GPU,
  renderer and build support; used by the engine at start.

### `bool nr_upscaler_backend_available(nr_gfx_upscaler u)` / `const char *nr_upscaler_backend_note(nr_gfx_upscaler u)`

- Purpose: whether a renderer runs the upscaler (false until integrated) and
  why not.

## render/gfx.h — MSAA (preparation)

### `int nr_gfx_msaa_max(const char *renderer)` / `bool nr_gfx_msaa_sanitize(...)` / `bool nr_gfx_msaa_backend_available(void)`

- Purpose: MSAA 2/4/8 on the GPU renderers (none on software); turned off
  while no renderer implements it.

## render/gfx.h — anisotropic filtering (preparation)

### `int nr_gfx_aniso_max(const char *renderer)` / `bool nr_gfx_aniso_sanitize(...)` / `bool nr_gfx_aniso_backend_available(void)`

- Purpose: 2/4/8/16x on the GPU renderers, only with bilinear texture
  filtering; turned off while no renderer implements it.

## render/cas.h — AMD FidelityFX CAS (preparation)

### `bool nr_cas_renderer_ok(const char *renderer)` / `float nr_cas_clamp_sharpness(float s)` / `bool nr_cas_sanitize(...)`

- Purpose: CAS on OpenGL and Direct3D 9/10/11/12; strength 0..1; off with
  FSR 1.0 (RCAS already sharpens) and while no renderer implements it.

## platform/sysinfo.h

- `gpu_vendor_id`, `gpu_device_id`: PCI IDs of the adapter (DXGI on Windows,
  `/sys/class/drm` on Linux; the model of an NVIDIA GPU on Linux comes from
  `/proc/driver/nvidia`).

## render/fsr1.h — AMD FSR 1.0 window scaling (preparation)

### `bool nr_fsr1_renderer_ok(const char *renderer)`

- Purpose: FSR 1.0 is offered with OpenGL, Direct3D 10/11/12 and `auto`;
  not with Direct3D 9 or the software renderer.

### `bool nr_fsr1_applies(int in_w, int in_h, int out_w, int out_h)`

- Purpose: FSR only upscales: true when the destination is larger on at
  least one axis and smaller on none.

### `float nr_fsr1_clamp_sharpness(float stops)` / `bool nr_fsr1_sanitize(nr_gfx_settings *s, const char *renderer, bool backend, char *why, size_t n)`

- Purpose: RCAS sharpness kept within 0 (sharpest) … 2; FSR turned off when
  the renderer or the build cannot run it (`why` says which). Used by the
  engine at start.

### `bool nr_fsr1_backend_available(void)` / `const char *nr_fsr1_backend_note(void)`

- Purpose: whether a renderer runs the FSR passes (false until implemented)
  and why not.

## Native race diagnostics

| Source | Where to look |
| --- | --- |
| `src/app/main_headless.c` | Profile selection, scripted runs and diagnostics |
| `src/native/race.c` | Game-specific entries and bounded continuations |
| `src/native/geometry.c`, `geometry_paths.c`, `game_geometry.c` | Geometry operations and game call paths |
| `src/native/step.h`, `step.c`, `step_ranges.c` | Instruction-level models that continue declined native calls in C, decoded at run time from the user's game; `scripts/gen_steps.py` recomputes the covered ranges and `tests/step_check.c` (`nr_step_check`) compares the models with the interpreter |
| `scripts/race_metrics.py` | Paired execution counts and coverage against the saved baseline |
| `scripts/race_audit.py`, `scripts/race_unmapped.py` | Refusal analysis and candidate ownership of unmapped addresses |

See [FORMATS.md](FORMATS.md) for register effects, stack offsets and
the minimum accepted cycle windows.
