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

- Fields: `e[NR_PGXP_SIZE]` entries `{key, gen, x, y, w, used}` (key = packed
  screen coordinate as sent to the GPU); current generation `now`; CPU
  shadows `reg[32]` and `half[NR_PGXP_HALVES]`; `render` (PGXP on),
  `widescreen` and its state; statistics `hits`, `misses`, `conflicts`,
  `expired`, `dropped`, `derived`, `tri_full`, `tri_partial`,
  `tri_estimated`, `tri_none`, `ambiguous_resolved`, `overlay`,
  `ws_frames_3d`, `ws_frames_2d`, `ws_hud`, `ws_billboards`.
- `NR_PGXP_SIZE` 524 288 entries (open addressing, `NR_PGXP_PROBE` 64
  probes); `NR_PGXP_MAX_AGE` 4 display flips; `NR_PGXP_CAND` 8 depths per
  pixel; `NR_PGXP_PAIR` 8 halves at most between the two of a vertex;
  `NR_PGXP_NEAR` 256 polygons between two that share a corner.
- `last[NR_PGXP_LAST]`: the entries stored last (what the CPU has just
  projected); `tris`: polygons recorded, and in `used` of an entry the last
  one that took it.
- `pres[NR_PGXP_PRES]`: low byte of the newest generation stored under each
  hash; a lookup whose byte is not live misses at once. `reach[8]`: largest
  probe distance of each generation's stores; lookups scan only that far.
- Allocated by the app when `pgxp` or `widescreen` is on; shared by the GTE,
  the CPU tracking and the GPU recorder.

### `void nr_pgxp_tick(nr_pgxp *c)` / `void nr_pgxp_frame_done(nr_pgxp *c)`

- Purpose: advance the generation and count how the finished frame was
  shown (widescreen). Called by the GPU on every display flip.

### `void nr_pgxp_store_gen(nr_pgxp *c, u32 key, float x, float y, float w, u32 gen)`

- Purpose: `nr_pgxp_store` with a generation: the CPU tracking stores a
  derived vertex with the one of its source, so both expire together.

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
  `peek` does not. With the scene effects on, the two generations before the
  newest come too (`nr_pgxp_vtx.old`), except those with the depth of a newer
  one: they are the same vertex.

### `bool nr_pgxp_read(nr_pgxp *c, u32 key, nr_pgxp_vtx *out)` / `nr_pgxp_just`

- Purpose: the vertex the CPU reads: of several on one pixel the one stored
  last (`nr_pgxp_just`: among the last `NR_PGXP_LAST` only), else the first
  candidate. Sets `just`, which the register shadows carry on.

### `bool nr_pgxp_choose(const nr_pgxp_vtx c[3][NR_PGXP_CAND], const unsigned n[3], unsigned pick[3])`

- Purpose: picks one candidate per vertex so the polygon's depths agree best
  (smallest ratio between the largest and smallest depth). Vertices of an
  earlier frame count less, a mixture of frames less still, and one that a
  polygon just before has too (`nr_pgxp_vtx.shared`) more.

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
  vertices to the cache on SW and on the second half of an SH pair (written
  within `NR_PGXP_PAIR` halves of the first). In a sum of a vertex projected
  just now and a number that looks like an older one, the number is a number.
- Invariant: never changes the machine; a shadow is used only while its
  register still holds the described value.

### `void pgxp_cpu_reset(nr_pgxp *c)`

- Purpose: clears the register and half-word shadows.

## psx/gpu.c — PGXP and widescreen in the recorder

- `pgxp_triangle`: precise positions and depths per polygon (full, partial
  with estimated depth, or none).
- `join_blended`: a blended polygon among the 3D of which no vertex is known
  goes with the one it touches.
- `scene_sort_frame`: which camera each polygon belongs to (those that found
  their vertices in the frame before go to the same player's), and where the
  backdrop ends.
- `pgxp_sort_frame` (at every vblank with a recorder): commands after the
  last fully projected polygon are drawn at the game's integer positions;
  in widescreen, decides 3D or 4:3 for the frame
  (`nr_rdisplay.pillarbox`; `ws_menu`: 3D inside an opaque 2D picture),
  narrows the HUD around the screen centre and
  billboards (`RF_BILLBOARD`) around their own centre, and sets the GTE
  narrowing (`gte.ws_num`/`ws_den`) for the next frame.
- `ws_mirror`: in widescreen, narrows the drawing area of the rear-view mirror with
  the 3D in it.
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

### `bool any_thread` (in `nr_vbackend`)

- Once started, `configure`, `sync`, `execute` and `present` may be called from
  another thread than `init`, one call at a time (Vulkan, Direct3D 10, 11, 12).

### `bool device_lost` (in `nr_vbackend`)

- Set by `present()` when Direct3D reports the device lost/removed/hung; the
  frontend shuts the renderer down and opens it again (or the next one that
  works).

## render/gpucaps.h — GPU identification

### `void nr_gpu_detect(u32 vendor_id, const char *gpu_name, nr_gpu_caps *out)`

- Purpose: NVIDIA RTX series (20/30/40/50, with GeForce, TITAN, Quadro RTX,
  RTX A, Ada Generation and RTX PRO Blackwell names) and AMD RDNA 2, 3 and 4
  (Radeon RX 6000 to 9000, Radeon AI PRO R9000, Ryzen with that graphics) from
  the PCI vendor and the adapter name.
- Tests: `test_upscale` in `tests/test_regressions.c`.

## render/upscale.h — temporal upscalers: the rules

### `bool nr_upscaler_gpu_ok(...)`, `bool nr_upscaler_renderer_ok(...)`, `bool nr_upscale_mode_ok(...)`, `nr_gfx_frame_gen nr_frame_gen_max(...)`

- Purpose: the rules of the table in GRAPHICS.md (Direct3D 12 or Vulkan; DLSS: RTX;
  FSR 2/3: any GPU; FSR 4: RDNA 2 and newer; no Native AA for FSR 2; frame
  generation: none, it is not implemented).

### `void nr_upscale_input_size(nr_gfx_upscaler u, nr_gfx_upscale_mode m, int out_w, int out_h, int *in_w, int *in_h)`

- Purpose: render size per mode, with each SDK's published ratios.

### `void nr_upscale_plan(nr_gfx_settings *s, int win_w, int win_h, int max_scale)` / `void nr_upscale_lower(nr_gfx_settings *s, int internal_scale)`

- Purpose: for a window of this size, the internal resolution (a whole number
  of times the console's) and `upscale_out`, the size of the result; turns
  supersampling and MSAA off. `nr_upscale_lower` follows a resolution lowered
  while playing (dynamic resolution, limit of the graphics card).

### `bool nr_upscale_sanitize(nr_gfx_settings *s, const nr_gpu_caps *gpu, const char *renderer, char *why, size_t n)`

- Purpose: lowers upscaler, mode, model and frame generation to what the GPU,
  renderer and build support; used by the engine at start.

### `bool nr_upscaler_backend_available(nr_gfx_upscaler u)` / `const char *nr_upscaler_backend_note(nr_gfx_upscaler u)`

- Purpose: whether this build can run the upscaler (made with its SDK's
  declarations) and why not. `nr_upscaler_library` and
  `nr_upscaler_library_present` name the player's file and look for it next to
  the program.

## platform/upscalers.h — DLSS and FSR 2/3/4 on Direct3D 12 and Vulkan

### `nr_ups *nr_ups_open(const nr_ups_device *device, nr_gfx_upscaler which, nr_gfx_dlss_model model, char *err, size_t n)`

- Purpose: loads the player's library and starts it. NULL with the reason when
  the build, the file, the driver or the card does not allow it. DLSS is
  started by the driver's NGX library, found through the registry.

### `bool nr_ups_run(nr_ups *u, void *list, const nr_ups_frame *f, char *err, size_t n)`

- Purpose: records one picture (one per player in split screen, each with its
  history) into the command list. The list's descriptor heaps, root signature
  and pipeline are lost. `nr_ups_resizes` says before it whether the card
  must be idle, because the sizes changed.

## platform/vulkan/vk_glsl.h — shaders of the Vulkan renderer

### `char *nr_vk_source(int which)`

- Purpose: complete GLSL of program `which` (`NR_VKS_*`): the OpenGL shaders with
  Vulkan's places for what they read, the scene effects with all options in one
  program (`nr_fx_source` with `NR_FXL_VK`, or `NR_FXL_VKRQ` with rays by the
  card), and AMD's passes in builds that have them. malloc'd.
- Tests: `test_spirv` in `tests/test_scene.c`.

### `u32 nr_fx_flags(int prog, const nr_scene_settings *s)` (render/scenefx.h)

- Purpose: the options of a scene effect that the settings turn on: `#define F_...`
  for the renderers that compile at run time, specialisation constants for
  Vulkan.

## render/gfx.h — MSAA (preparation)

### `int nr_gfx_msaa_max(const char *renderer)` / `bool nr_gfx_msaa_sanitize(...)` / `bool nr_gfx_msaa_backend_available(void)`

- Purpose: MSAA 2/4/8 on the GPU renderers (none on software); turned off
  while no renderer implements it.

## render/gfx.h — anisotropic filtering (preparation)

### `int nr_gfx_aniso_max(const char *renderer)` / `bool nr_gfx_aniso_sanitize(...)` / `bool nr_gfx_aniso_backend_available(void)`

- Purpose: 2/4/8/16x on the GPU renderers, only with bilinear texture
  filtering; turned off while no renderer implements it.

## render/cas.h — AMD FidelityFX CAS

### `bool nr_cas_renderer_ok(const char *renderer)` / `float nr_cas_clamp_sharpness(float s)` / `bool nr_cas_sanitize(...)`

- Purpose: CAS on OpenGL, Vulkan and Direct3D 9/10/11/12; strength 0..1; off with
  FSR 1.0 (RCAS already sharpens) and in builds without the AMD code
  (`nr_cas_backend_available()` is true only with `-DNR_CAS=ON`).

## render/edgefilter.h — texture filter `edges`

### `void nr_edge_weights(const nr_edge_texel s[16], float tx, float ty, float texels, float w[4])`

- Purpose: how much each of the four texels around a sample counts, so that outlines are
  smooth and gradients stay as with the bilinear filter.
- Input: sixteen texels, rows from above, the sample between the middle four at
  (`tx`, `ty`) from 0 to 1; `texels`: size of a pixel in texels (the smaller, the
  sharper the step between unlike colours; from 0.9 on nothing is sharpened).
- Output: weights of left and right above, left and right below; their sum is 1.
- Kept identical to `edges()` in `src/platform/gl_shaders.h` and
  `src/platform/win32/d3d_shaders.h` (SM 4.0+). Method: GRAPHICS.md "Texture filters".
- Tests: `picture filters` group in `nrtests`, scenes `edges` and `edges_scene`.

`nr_gfx_filter_name(int filter)` gives the name of a `GFX_FILTER_*` in the settings.

## render/film.h — films

### `bool nr_film_smooth(u32 *px, int w, int h)`

- Purpose: takes the marks of the compression out of a picture of a film, in place.
- Input: red in the low byte, blocks from its corner on. `false`: no memory, unchanged.
- Called by `nr_app_picture` for 24-bit pictures with `video.film_smoothing`.

## render/fxaa.h — FXAA

### `void nr_fxaa(const u32 *src, u32 *dst, int w, int h, struct nr_pool *pool)`

- Purpose: FXAA of an RGBA picture (the engine's own implementation of
  Lottes' method; thresholds `NR_FXAA_EDGE_MIN`/`NR_FXAA_EDGE_REL`,
  sub-pixel blend `NR_FXAA_SUBPIX`, `NR_FXAA_STEPS` search steps of
  `nr_fxaa_step(i)` pixels). The GPU shaders `ps_fxaa` follow it step for
  step. Alpha is kept; `src` and `dst` must differ; `pool` may be NULL.

## render/ffx.h — AMD FidelityFX passes (FSR 1.0, CAS)

### `const char *nr_ffx_source(nr_ffx_src which)`

- Purpose: the AMD headers embedded at build time (`ffx_a.h`, `ffx_cas.h`,
  `ffx_fsr1.h`; generated `nr_ffx_src.c`), or NULL when the build does not
  include them.

### `char *nr_ffx_join(const char *const *parts, int n)`

- Purpose: concatenates the parts of a shader program (renderer code, AMD
  headers, glue, entry points) into a new string; NULL if a part is missing.
  The caller frees it.

### `nr_ffx_plan nr_ffx_plan_frame(const nr_gfx_settings *s, bool fsr1_ready, bool cas_ready, int in_w, int in_h, int out_w, int out_h)`

- Purpose: which passes run for a frame. FSR 1.0 when it is selected, the
  renderer built it and it enlarges (`nr_fsr1_applies`); CAS when it is on,
  built, and FSR 1.0 is not selected. Used by every GPU renderer's present,
  which runs them in AMD's order (header comment of `render/ffx.h`): tone
  mapping and colour first (`nr_gfx_grading_identity` tells when there is
  none), the screen effects after them.

## platform/sysinfo.h

- `gpu_vendor_id`, `gpu_device_id`: PCI IDs of the adapter (DXGI on Windows,
  `/sys/class/drm` on Linux; the model of an NVIDIA GPU on Linux comes from
  `/proc/driver/nvidia`).

## render/fsr1.h — AMD FSR 1.0 window scaling

### `bool nr_fsr1_renderer_ok(const char *renderer)`

- Purpose: FSR 1.0 is offered with OpenGL, Vulkan, Direct3D 10/11/12 and `auto`;
  not with Direct3D 9 or the software renderer.

### `bool nr_fsr1_applies(int in_w, int in_h, int out_w, int out_h)`

- Purpose: FSR only upscales: true when the destination is larger on at
  least one axis and smaller on none.

### `float nr_fsr1_clamp_sharpness(float stops)` / `bool nr_fsr1_sanitize(nr_gfx_settings *s, const char *renderer, bool backend, char *why, size_t n)`

- Purpose: RCAS sharpness kept within 0 (sharpest) … 2; FSR turned off when
  the renderer or the build cannot run it (`why` says which). Used by the
  engine at start.

### `bool nr_fsr1_backend_available(void)` / `const char *nr_fsr1_backend_note(void)`

- Purpose: whether the build includes the FSR passes (true only with
  `-DNR_FSR=ON`) and a note for the log. A renderer that cannot compile them
  logs why and uses `scaling`.

## Native race diagnostics

| Source | Where to look |
| --- | --- |
| `src/app/main_headless.c` | Profile selection, scripted runs and diagnostics |
| `src/native/geometry.c`, `game_geometry.c` | Geometry operations and game call paths |
| `src/native/step.h`, `step.c`, `step_ranges.c` | Instruction-level models that continue declined native calls in C and run the model-only routines (`MODEL_ONLY` in `scripts/gen_steps.py`), decoded at run time from the user's game; `scripts/gen_steps.py` recomputes the covered ranges and `tests/step_check.c` (`nr_step_check`) compares the models with the interpreter |
| `scripts/race_metrics.py` | Paired execution counts and coverage against the saved baseline |
| `scripts/race_audit.py`, `scripts/race_unmapped.py` | Refusal analysis and candidate ownership of unmapped addresses |

See [FORMATS.md](FORMATS.md) for register effects, stack offsets and
the minimum accepted cycle windows.

## disc/chd.h — CHD version 5 images

### `nr_chd *nr_chd_open(const char *path, char *err, size_t errlen)` / `void nr_chd_close(nr_chd *c)`

Opens a CD image in MAME's CHD v5 format: reads the header, decodes and
checks the hunk map (CRC-16) and the `CHT2`/`CHTR` track metadata. Returns
NULL with a message for other versions, parent (delta) CHDs, codecs it does
not know (`cdzs`, `zstd`, `huff`) or damaged maps. `nr_chd_is_chd(path)`
checks the magic only.

### `int nr_chd_track_count(const nr_chd *c)` / `const nr_chd_track *nr_chd_track_get(const nr_chd *c, int index)`

The tracks: type (`MODE1`, `MODE1_RAW`, `MODE2_RAW`, `AUDIO`, …), frames,
pregap (and whether it is stored), postgap and the first frame in the file
(each track is padded to a multiple of 4 frames).

### `bool nr_chd_read_frame(nr_chd *c, u32 frame, u8 out[NR_CHD_FRAME])`

One 2448-byte frame (sector + subcode) by its index in the file: decodes the
hunk (`cdlz`, `cdzl`, `cdfl`, `lzma`, `zlib`, uncompressed, self or
uncompressed-copy references), checks its CRC-16 and rebuilds the sync
pattern and ECC of data sectors that were stored without them. Audio frames
are big-endian, as stored. Keeps the last 4 hunks.

### `u16 nr_chd_crc16(...)`, `void nr_chd_ecc_generate(u8 sector[2352])`, `u32 nr_chd_type_size(nr_chd_type t)`

CRC-16-CCITT (initial `FFFF`), ECMA-130 P/Q parity (and EDC) of a Mode 1 or
Mode 2 Form 1 sector, and the size of a sector of a track type.

## common/inflate.h — DEFLATE

### `bool nr_inflate_raw(const u8 *src, size_t src_len, u8 *dst, size_t dst_cap, size_t *out_len, size_t *in_used)` / `bool nr_inflate_zlib(...)`

RFC 1951 (stored, fixed and dynamic Huffman blocks) and RFC 1950 (zlib
header, Adler-32 checked). False on malformed data or when `dst` is too
small; never reads or writes out of bounds. Used by the CHD reader and the
PNG reader.

## render/texrep.h — texture replacement

### `void nr_texrep_reset(void)` / `void nr_texrep_load_dir(const char *dir, const char *rel)` / `void nr_texrep_set_dump(const char *dir)` / `bool nr_texrep_active(void)`

Clears the registry; lists the `<index>[_<clut>].png` files of a pack's
`textures/` folder (loaded when first used); sets the dump folder. Active
when a pack has textures or a dump folder is set.

### `void nr_texrep_vram_upload(int x, int y, int w, int h)`, `nr_texrep_vram_write`, `nr_texrep_vram_draw`

Called by the GPU recorder: a CPU→VRAM upload (a picture that can be
identified), a fill or VRAM copy, and an area the GPU draws on (never
replaced). They keep, per VRAM word, the upload it belongs to and, per
16×16 block, a generation counter.

### `void nr_texrep_resolve(const u16 *vram, nr_rcmd *c)`

For a textured primitive: finds the upload under its texture rectangle,
hashes the picture (FNV-1a 64 of the texels' indices, in its upload
rectangle clamped to the texture page) and the palette, looks for
`<index>_<clut>` then `<index>`, packs the PNG into the 4096×4096 atlas and
sets `c->rep` and the page / atlas rectangles. With a dump folder, writes
the picture as a PNG once. Results are cached until the blocks change.

### `int nr_texrep_placed(void)` / `bool nr_texrep_image_get(int entry, nr_texrep_image *out)`

Number of pictures in the atlas and each one's place and pixels; the
renderers upload new ones to their atlas texture.

## mods/assets.h — sound and stream packs

### `void nr_assets_reset(void)`, `void nr_assets_load_mod(const char *moddir, const char *rel, nr_disc *disc)`, `void nr_assets_set_dump(const char *dir)`

Loads a mod's `textures/` (through texrep), `sounds/` and `audio/` folders.
`audio/<FILE.AV>/<stream>.wav` files are re-encoded into a copy of the
`.AV` file, which is then served by `nr_disc_overlay_file`.

### `const s16 *nr_assets_sound(void *user, const u8 *adpcm, u32 bytes, u16 pitch, u32 *samples)`

The SPU's `sound_lookup` hook: the replacement PCM of a sample (mono, 44.1
kHz) or NULL. With a dump folder, writes each new sample as a WAV at the
rate of its first pitch. `nr_assets_sample_hash` is the sample's identity:
FNV-1a 64 of its length and ADPCM data with the loop bits masked.

### `int nr_assets_replace_streams(u8 *data, u32 len, const char *const *names, const s16 *const *pcm, const u32 *frames, const int *channels, const int *rates, int n)`

Re-encodes named streams of an `.AV` file in place: `VAGM` (music) is
resampled to 14,262 Hz and cut or padded to the original length; `VAGB`
(speech) is stretched to the original length. The flag bytes (loop and end)
of every block are kept. Returns how many streams were replaced.

## app/gamestate.h — the game's data in RAM

### `bool nr_gamestate_read(psx *p, int player, nr_gamestate *s)` / `void nr_gamestate_format(...)`

Speed, lap and race position of human player 0 or 1, following the player car
pointer and the player's racer record ([RAM_MAP.md](RAM_MAP.md)); `position`
is 0 when unknown; false when there is no such car (menus, one player). Reads
only.

### `u32 nr_gamestate_racer(psx *p, u32 car)`

Address of the racer record of a car (lap, place, times: `NR_GS_RACER_*`), 0
when the car is not in the race. The records lie where the grid put them, so
nothing may read them at a fixed address.

### `int nr_gamestate_cheat(const char *name, int value, u16 *v)` / `void nr_gamestate_apply(psx *p, int cheat, u16 v)`

The first turns a named cheat value (`p1_lap`, `p2_lap`) into its number and
the value to keep, -1 when it knows neither; the second writes it where the
game keeps it now, every frame.

## native/extras.c — what the original left unused

`nr_extras_register(p, lost_truck, lost_lines)` puts the unused truck in the
roster and hooks the contact between two cars for the narrator's unused lines
(both options in [CONFIG.md](CONFIG.md#4-nrengineini)); called after the mods
are attached and only with the reference executable.
`nr_extras_state_loaded(p)` writes the trucks again after a snapshot.
`nr_lost_truck_parse(v)` reads the option; `nr_extras_lines_given()` and
`nr_extras_lines_unchecked(p)` are for the tests.

## formats — textures, tracks, audio, PNG

| Function | |
|---|---|
| `bool nr_cpag_decode(const u8 *res, u32 len, nr_image *img, int *regions, int *palettes, char *err, size_t errlen)` | level 0 of a `Cpag` page as RGBA (`PIX4` 4-bit or `PDAT` 8-bit, palette per `tReg` region, colour 0 transparent) |
| `int nr_ctrk_centerline(const u8 *res, u32 len, s32 (*pts)[3], int max)` | the `TCRV` points of a `Ctrk` (x, y, z) |
| `int nr_ctrk_textures(const u8 *res, u32 len, nr_track_tex *out, int max)` | the `TTEX` records of a `Ctrk`: four u, v corners and the page of each texture region (a face names its record with `tex & NR_TRACK_TEX_INDEX`) |
| `bool nr_track_tex_color(const nr_image *page, const nr_track_tex *t, u8 rgb[3])` | mean colour of the opaque texels of a region |
| `void nr_adpcm_encode_block(const s16 in[28], u8 flags, nr_adpcm_state *st, u8 out[16])` | SPU-ADPCM block: tries the 5 filters and 13 shifts, keeps the smallest error, carries the decoder's state |
| `s16 *nr_wav_read(const u8 *data, size_t len, int *channels, int *rate, u32 *frames)` | PCM WAV, 8 or 16-bit, 1 or 2 channels (also `WAVE_FORMAT_EXTENSIBLE`) |
| `void nr_resample_fit(const s16 *in, u32 in_frames, int channels, int ch, s16 *out, u32 out_frames)` | one channel stretched to a length (linear) |
| `u32 *nr_read_png(const u8 *data, size_t len, int *w, int *h)` / `bool nr_write_png_rgba(...)` | PNG reading (8-bit grey, RGB, palette with `tRNS`, grey+alpha, RGBA; not interlaced; up to 8192×8192, CRCs checked) and RGBA writing |

## audio/spatial.h — processed audio output

### `nr_spatial *nr_spatial_create(const nr_spatial_cfg *cfg, char *err, size_t errlen)` / `void nr_spatial_destroy(nr_spatial *s)`

Output rate (44.1/48/96 kHz), channels (2/6/8; headphones 2), mode (off,
speakers, headphones), ray tracing (off, occlusion, full), engine (own or
Steam Audio; falls back to own with a message), upmix, reverb level.

### `void nr_spatial_set_mesh(...)`, `void nr_spatial_update(nr_spatial *s, const nr_spatial_listener l[2], const nr_spatial_source src[24])`

The track mesh in metres with a material per triangle (`NR_MAT_*`, from
`u8 nr_spatial_material(r, g, b)`; absorptions in `nr_spatial_absorption`)
builds the ray tracing scene; once per frame the listeners (position,
right/up/forward; the second one valid only in a split screen), where each of
the 24 voices is (placed or not) and which listener hears it. Rays
for occlusion, reflections and the reverb run here; echoes keep what the
surface hit does not absorb and the reverb time follows the mean absorption
of the surfaces around the listener.

### `u32 nr_spatial_process(nr_spatial *s, const nr_spu_frame *in, u32 n, u32 queued, s16 *out, u32 cap)`

SPU output frames (44.1 kHz: stereo bed + 24 mono voices) to device frames;
`queued` drives the clock drift correction (0 offline). Processing in
blocks of 512 samples, soft knee above -1 dB.

### `void nr_spatial_pan_speakers(int channels, float azimuth, float g[8])` / `void nr_spatial_pan_half(int channels, float azimuth, int side, float g[8])` / `void nr_spatial_itd_ild(float azimuth, float itd[2], float alpha[2])`

The panning law (constant power in stereo, pairwise between neighbouring
speakers in SDL's 5.1/7.1 channel order), the same inside the half of the room
of one player of a split screen, and the head model (Woodworth's
time difference, Brown-Duda head-shadow alpha per ear).

## audio/rtscene.h — rays

`nr_rt_build(v, nv, tri, ntri, mat)` builds a bounding volume hierarchy
(median split, leaves of 4 triangles; `mat` NULL: every material 0);
`nr_rt_closest` returns the first hit, the triangle's normal facing the ray
and its material; `nr_rt_occluded` answers whether anything lies on a
segment. Coordinates in metres; built on one thread.

## app/audio_out.h — the engine's audio output

`nr_audio_opts` holds the `[audio]` settings (`nr_audio_opt_parse` for the
ini and `--audio`). `nr_audio_out_create` returns NULL when every setting is
at its default (the console's stereo output is then used as before);
otherwise it configures the SPU's output path and a `nr_spatial`, watches
the disc reads for the `.TRK` the game loads and builds its mesh.
`nr_audio_out_frame` (after each emulated frame) reads cars, cameras and sound
records and queues the frame's samples for the audio thread;
`nr_audio_out_pull` returns the device frames finished so far;
`nr_audio_out_sync` waits for the audio thread (used before writing the end
of a WAV).

## psx/psx.h — SPU output path

`spu_render_config(p, on, interp, game_reverb_pct)`, `spu_render_mask(p, mask)`
and `spu_pull_render(p, frames, n)`: per output sample an `nr_spu_frame`
with the masked voices one by one (after envelope, at the power of the
game's two volumes, with the main volume) and the rest as a stereo bed
(including CD audio and a share of the SPU reverb). Output only: the
emulated voices, capture buffers and reverb memory are unchanged; the cubic
interpolation applies to this path only.

## formats — track mesh

`bool nr_ctrk_mesh(const u8 *res, u32 len, nr_track_mesh *m)` decodes every
`TSEG` of a `Ctrk` resource into world-unit vertices and triangles (quads
split, faces with an index beyond their vertices dropped);
`nr_track_mesh_free`. `nrtool ctrk-obj DISC FILE OUT.obj` exports it.

## app/gamestate.h — cars, cameras, sound

`nr_gamestate_cars(p, out, max)` (the cars of the pool: id, type, racer,
speed, position), `nr_gamestate_camera(p, player, &cam)` (position and the
view record's right/up/forward, or a look-at fallback),
`nr_gamestate_voices(p, &cam, out[24])` (placed or not, owner id, position).

## common/thread.h — worker thread

`nr_worker_new(fn, ctx)` starts one thread that runs `fn(ctx)` after each
`nr_worker_kick` until `fn` returns (nothing left to do);
`nr_worker_sync` waits until `fn` has run after the last kick;
`nr_worker_lock`/`nr_worker_unlock` guard the data shared with `fn`;
`nr_worker_free` lets the queued work finish and stops the thread;
`nr_worker_wait` and `nr_worker_signal`, with the lock held, sleep until the shared
data changed and say so. Used by the audio output, the baked light and the
thread that draws; the software renderer uses the pool (`nr_pool_*`).

## platform/drawer.h — the thread that draws

`nr_drawer_open(a, vb)` starts it, or returns NULL where drawing and emulation have to take
turns (`video.draw_thread = 0`, a renderer without `any_thread`, texture packs,
dynamic resolution...). `nr_drawer_field` hands over the field `nr_app_frame` has just
recorded, with copies of the game's memory and of the overlay, and gives the console
another list; it waits while all three are in use. `nr_drawer_wait` returns when
everything is drawn: call it before anything else touches the renderer, its settings or
the window. `nr_app.scene_apart` leaves `nr_app_scene` (materials, geometry, baked
light) to the thread. `nr_drawer_tests` checks the order and the contents with a
renderer that only takes notes.

## render/scenefx.h — scene effects

### `nr_fx *nr_fx_new(const nr_fx_ops *ops)`, `void nr_fx_configure(nr_fx *fx, const nr_gfx_settings *s)`, `void nr_fx_execute(...)`, `int nr_fx_picture(nr_fx *fx, const nr_rdisplay *d, int *w, int *h)`

A GPU renderer gives the operations of `nr_fx_ops` (programs, textures,
full-screen passes, triangles) and calls `nr_fx_execute` instead of
`nr_gpu_replay` while `nr_fx_active`; `nr_fx_picture` returns the texture to
show, or -1 for the plain picture. The effects of the game (smoke, fire,
shields) are drawn by `draw_effects` over the lit picture of each view
(programs `show` and `effect`), by distance or in the console's order
(`own_place`, `draw_order`). Each view adds up its own history: two players and
a rear-view mirror of each (`LANES`, `lane_of`).

### `bool nr_scene_parse(nr_scene_settings *s, const char *key, const char *value)`, `bool nr_scene_format(...)`, `void nr_scene_preset(nr_scene_settings *s, int preset)`

Settings of `[scene]` by name, back to text, and the quality levels
(`render/scene_settings.h`).

## app/scene_track.h, app/scene_light.h, app/trackmesh.h

`nr_scene_track_attach` classifies each perspective transform (camera,
object, scale; the puffs of an emitter, by the routine that projects them)
while it is on; `nr_trackfiles_look` reads which track the race was loaded from in the
game's memory, every frame, and `nr_trackfiles_mesh` decodes its mesh; `nr_scene_light_at` returns the baked light of a point, or
-1 until its thread has traced it.

## render/dynres.h, audio/ambience.h

`nr_dynres_frame` decides the internal resolution from the time of the
emulation and of the drawing; `nr_ambience_mix` adds rain and wind to the
finished sound.

`nr_fx_ops.program_dxr` and `rays` are set by a renderer whose card traces
rays itself: it finds the compiled program by the CRC32 of its
`NR_FXL_SM6` source and builds the trees from `nr_rtgeo` and the instances.
`program_vk` is set by the Vulkan renderer instead: its programs are compiled
already, and the options (`nr_fx_flags`) are given as specialisation constants.

## render/gpulimit.h, platform/gpuload.h, common/thread.h

`nr_gpulimit_init` lists the steps from the player's supersampling and
resolution down to the console's; `nr_gpulimit_reading` takes a measurement and
tells when `step[at]` changed; `nr_gpulimit_show` says whether a frame is shown.
Decisions only. `nr_gpuload_open` / `nr_gpuload_worked` give the seconds of work
at the card's highest clock (NULL when the system does not tell; the OpenGL
renderer then measures itself, `nr_vbackend.measure`). `nr_cpu_share` keeps the
program to part of the logical processors.

## app/gamescene.h, app/scene_geom.h

`nr_game_track_read`, `nr_game_model_read` and `nr_game_instance_get` decode
the track, a model and the models being drawn from the emulated RAM (checked,
read only); `nr_game_model_sig` tells whether a model changed (the game gives a
car other pictures while a prize works on it). `nr_scene_geom_backdrop` finds
where the backdrop ends. `nr_game_wheels_get` reads where the wheels of a car sit.
`nr_scene_geom_memory` gives it a copy of the memory to read. `nr_scene_geom_frame` fills `nr_rlist.x` (triangles for a depth
buffer), marks the console's triangles they replace and lists the meshes for
shadows, probe and rays.

## render/tess.h, render/rtgeo.h, mods/models.h

`nr_tess_run` splits a curved patch; `nr_rtgeo_add` puts a mesh in the
textures for the rays and `nr_rtgeo_trace` walks them like the shader;
`nr_user_model_parse` reads an OBJ, `nr_user_model_find` gives the one that
replaces a model.

## input/input.h, psx/psx.h, platform/nr_sdl.h — DualShock

`nr_pad_has_sticks` tells whether a controller has two sticks, `nr_pad_sticks`
where they are as a DualShock sends them (right x, right y, left x, left y; 80h in the
middle), `nr_pad_rumble` runs its motors for at most a second (`false`: it has
none that answer). The machine asks through `host.pad_sticks` (`false`: a digital
controller is in that port) and tells through `host.pad_rumble`; `src/psx/sio.c` holds
the protocol. `nr_sdl_virtual_pad` adds a controller made of software, for tests.

## common/thread.h, platform/present.h, app/scene_light.h (tests)

`nr_cpu_limit` keeps the program to a share of the processors (the last ones
it may use) and below normal priority; `nr_cpu_count` counts those left.
`nrtests` and `nr_render_check` call it. `nr_present_fill` and
`nr_video_fit_settings` are what the window and `nr_render_check` share, so
the check shows what the window would. `nr_scene_light_sync` waits for the
baked light: with it a picture depends on the game alone, without it on how
fast the thread was.
