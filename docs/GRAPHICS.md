# Graphics enhancements and renderers

Every enhancement acts **only on the picture shown to the player**. The
emulated console keeps drawing into its 1024×512 VRAM exactly as the hardware
would (this is what the game reads back); in parallel the emulated GPU records
a list of drawing commands (`src/render/rlist.h`) that an enhanced renderer
replays into a high-resolution copy. No game file is read differently or
modified, and no texture or model is replaced.

Verification: with `--internal-res 2 --aa 4` (and the other options) the
console VRAM stays identical, CRC for CRC, to a run without enhancements (the
`[swr]` group of `nrtests` with a synthetic scene, and the "enhanced render"
check of the game-data tests). The exceptions, which **do change** what the
game computes, are widescreen (it narrows the projection, see "Widescreen") and
the options that only change the pace (frame-rate modes and the physics step,
see [CONFIG.md](CONFIG.md)).

All options are set in the **launcher** (Graphics and Effects tabs) or in
`nrengine.ini`; they are no longer changed while the game is running.

## Options

The set of options follows the Silent Hill PC port used as a reference
(internal resolution, VSync, frame-rate limit, dithering, texture filtering,
scaling modes, picture adjustment, post-processing, tone mapping, PGXP and
widescreen). The implementation is this engine's own.

| Option (`[video]`) | Values | Effect |
|---|---|---|
| `renderer` | `auto`, `opengl`, `vulkan`, `d3d9`, `d3d10`, `d3d11`, `d3d12`, `software` | API used (see below) |
| `internal_resolution` | 1–8 | draws the scene at 320×240 × N |
| `antialiasing` | 1, 2, 4, 8, 16 | real supersampling: 2 = 2×1, 4 = 2×2, 8 = 4×2, 16 = 4×4 samples per pixel, resolved by averaging |
| `true_color` | 0/1 | Gouraud shading, blending and texture modulation in 24-bit instead of 15-bit |
| `dithering` | 0/1 | the console's 4×4 dithering (on by default; off removes the pattern) |
| `texture_filter` | `nearest`, `bilinear`, `edges` | textures of the 3D: the console's square texels, soft, or smooth outlines ([below](#texture-filters)). Honours transparency (texel 0) and texture windows. The numbers 0, 1 and 2 of older files still work (2 = bilinear here and in `sprite_filter`) |
| `sprite_filter` | `nearest`, `bilinear`, `edges` | the same for the 2D: letters, HUD, menus |
| `film_smoothing` | 0/1 | films without the marks of their compression ([below](#films)) |
| `scaling` | `integer`, `nearest`, `bilinear`, `sharp`, `lanczos`, `fsr1` | how the picture is fitted to the window; `lanczos`: sharper than bilinear, without halos, and nothing is skipped when the picture is larger than the window; `fsr1` = AMD FSR 1.0 (see "AMD FSR 1.0") |
| `fsr1_sharpness` | 0–2 | FSR 1.0 sharpening (RCAS): 0 sharpest, 2 softest |
| `aspect` | `4:3`, `stretch`, `16:9` | picture proportion in the window |
| `post_fx` | `off`, `crt`, `scanlines`, `vignette`, `colorgrade`, `grain`, `sharpen`, `cinematic` | post-processing effect |
| `post_fx_strength` | 0–1 | effect strength |
| `tonemap` | `off`, `reinhard`, `aces`, `filmic` | tone curve applied to luminance in linear light (see "Tone mapping and grading") |
| `cas`, `cas_sharpness` | 0/1, 0–1 | AMD FidelityFX CAS on the final picture (see "AMD FidelityFX CAS") |
| `brightness`, `contrast`, `saturation`, `gamma` | −1..1, 0.5..1.5, 0..2, 0.5..2 | picture adjustment |
| `vsync` | 0/1 | vertical sync |
| `pgxp` | 0/1 | sub-pixel vertex precision and perspective-correct textures (see "PGXP") |
| `widescreen` | 0/1 | 16:9 picture: wider field of view, HUD kept in proportion, menus at 4:3 (see "Widescreen") |
| `fps` | `original`, 20, 30, 60 | see "Frame rate" |
| `show_fps` | 0/1 | shows the game and display frame rates in a corner |

The grading/tone-mapping formulas are the same in the software renderer and in
the shaders (`src/render/gfx.c`, `src/platform/gl_shaders.h`,
`src/platform/win32/d3d_shaders.h`).

### Tone mapping and grading

The console produces a standard-range picture; it has no highlights above
white for a tone curve to compress. The tone curves are therefore used as
look curves, with these rules (0.0.4-alpha01):

- the picture is converted from sRGB to linear light, the curve is applied to
  the luminance (BT.709 weights) and the colour is scaled by the luminance
  ratio, so hues do not shift;
- every curve is normalised so black stays black and white stays white;
- the scale is limited so the largest channel never exceeds 1, so saturated
  yellow, orange and cyan keep their saturation instead of clipping;
- exposure: Reinhard 1.0, ACES (Narkowicz fit) 1.2, filmic (Hable) 2.0.

ACES and filmic are S-curves: they darken the darkest tones and brighten the
middle. That is their nature, not a defect. For the console's look keep
`tonemap = off`.

`colorgrade` and `cinematic` apply a warm white balance that keeps the
luminance of every pixel, plus a vibrance boost (up to 15 % × strength) that
is smaller for colours that are already saturated, and are fitted back into
the displayable range by moving towards grey instead of clipping a channel.

Before 0.0.4-alpha01 the curves were applied per channel to the gamma-encoded picture:
white came out at 75 % (ACES), dark tones were crushed, saturated colours
shifted hue and clipped, and `cinematic` raised saturation by 12 % with hard
clipping.

### Memory limit

Internal resolution × anti-aliasing grid is limited by the detected memory as
well as by the renderer (`src/platform/sysinfo.c`, `nr_gfx_fit`). The engine
and the launcher read the installed RAM, the CPU thread count and, on Windows
(DXGI) and on Linux with `amdgpu`, the dedicated memory of the graphics card.
GPU renderers may use half of the dedicated video memory for the three
high-resolution VRAM copies; the software renderer may use a quarter of the
RAM for its two copies. One copy at factor F per axis takes
1024·F × 512·F × 4 bytes (F = 16 → 512 MiB). The launcher only offers the
combinations that fit; the engine logs the detected hardware and any
reduction. When the video memory cannot be read (NVIDIA or Intel on Linux)
only the renderer limit applies.

### Resolution × anti-aliasing limit

The high-resolution copy is 1024·N·ax × 512·N·ay pixels (N = internal
resolution, ax×ay = AA grid). The product per axis must fit the API's texture
limit:

| Renderer | Maximum per axis (N × grid) | Valid examples |
|---|---|---|
| `opengl` | `GL_MAX_TEXTURE_SIZE` / 1024 (16384 → 16) | 4× + AA 16x; 8× + AA 2x |
| `vulkan` | `maxImageDimension2D` / 1024, up to 16 | as `d3d12` |
| `d3d12`, `d3d11` (feature level 11_0+) | 16 (16384×8192) | 4× + AA 16x; 8× + AA 2x |
| `d3d11` at level 10_x, `d3d10` | 8 (8192×4096) | 4× + AA 4x; 2× + AA 16x |
| `d3d9` | the card's `MaxTextureWidth/Height`, up to 16 | usually 4–16 |
| `software` | 16 (memory: 512 MB at 16) | |

If a combination does not fit, the engine keeps the largest internal
resolution that fits and logs a warning. High combinations need a lot of video
memory and GPU time.

## Renderers

All GPU renderers draw the whole command list on the GPU (polygons, lines,
sprites, fills, VRAM copies and uploads), including 4/8-bit palettes, texture
windows, the console's four semi-transparency modes and dithering. They share
the replay logic in `src/render/gpu_replay.c`.

`auto` tries, in this order: Windows — Direct3D 11 → OpenGL → Direct3D 10 →
Direct3D 9 → software; Linux and other systems — OpenGL → Vulkan → software. When a
renderer chosen explicitly fails, the engine falls back to the next one and
logs why.

| API | Platforms | Features used | Notes |
|---|---|---|---|
| **OpenGL 3.3 core** | Windows, Linux, BSD | GLSL 3.30 with integer textures (exact palette and 15-bit decoding), framebuffer objects up to `GL_MAX_TEXTURE_SIZE`, blend equations with reverse subtract; functions loaded with `SDL_GL_GetProcAddress` (no GLEW/GLAD needed) | default on Linux; validated with Mesa (llvmpipe) |
| **Vulkan** | Windows, Linux | Vulkan 1.0 (ray tracing: 1.2 with `VK_KHR_ray_query`); SPIR-V compiled beforehand; its library belongs to the graphics driver and is loaded at run time | since 2026-12-28; everything Direct3D 12 does, and the only one that does it on Linux ([below](#vulkan)) |
| **Direct3D 12** | Windows 10+ | pre-built PSOs for every blend combination, root constants, 64 MB upload ring (a larger upload is skipped with one warning), explicit barriers, flip-discard swap chain | see validation |
| **Direct3D 11** | Windows 7+ | Shader Model 4/5 with integers, 16384² render targets, staging copies | default on Windows |
| **Direct3D 10/10.1** | Windows Vista+ | same SM4 shaders as D3D11 | 8192² limit |
| **Direct3D 9 (Ex)** | Windows Vista+ | Shader Model 3 (equivalent floating-point arithmetic), dynamic BGRA textures, `StretchRect` for VRAM reads | for old cards |
| **software** | all | multithreaded C renderer | presented through SDL |

The Direct3D libraries and the shader compiler (`d3dcompiler_47.dll`, part of
Windows 8.1+ and of an updated Windows 7) are loaded at run time. OpenGL needs
a driver that offers a 3.3 core profile (any GPU from about 2010 onwards;
Mesa 10+ on Linux).

### Vulkan

`src/platform/vulkan/vb_vulkan.c` does what the Direct3D 12 renderer does, on
Windows and Linux: the replay with MSAA and the mask bit, FXAA, FSR 1.0 and CAS,
the HUD in a layer, every scene effect, rays traced by the card, DLSS and (on
Windows) FSR 2/3/4.

- **Shaders.** They are the OpenGL renderer's and `scenefx.fx`, compiled to
  SPIR-V by `scripts/gen_spirv.py` and kept packed in `spirv.h` (143 KB): who
  plays or builds needs no shader compiler. The options of a scene effect are
  specialisation constants, so one program holds all of them and the driver
  drops what is off. `src/platform/vulkan/vk_glsl.c` gives the text; the test
  `scene` fails while the compiled programs are not of the current sources.
  AMD's FSR 1.0 and CAS cannot be kept like this (their code is not in the
  repository): the build compiles them when it has the code and
  `glslangValidator`.
- **Rays by the card** (`rt_dxr`, the same setting as DXR): one tree per mesh and
  one over the cars, asked with ray queries from the same pixel shaders. Cards
  without `VK_KHR_ray_query` use the shaders. Whatever Vulkan driver has the
  extension will do, on Linux too.
- **Window.** The picture is finished in an image of the window's size and copied
  to the swap chain at the end, because the formats of swap chains differ.
- **Diagnosis.** `NR_VK_DEBUG=1` turns on Khronos' validation layer when it is
  installed and writes its complaints to the log; `NR_VK_DEVICE=n` takes another
  graphics card; `NR_VK_NO_RAYS=1` leaves the card's ray tracing out;
  `NR_GPU_TIME=1` measures the card's work.

Checked on 2026-12-28 on Windows 10 with a GeForce RTX 3060 (driver 621.47):

| Check | Result |
|---|---|
| The 20 cases of `tests/render_cases.txt` against Direct3D 11 (`rays_high`: Direct3D 12), 960×720 | none failed. Without scene effects within 1/255 (3/255 with FSR 1.0); with them at most 26/255, on one or two pixels of 691,200, and on six in the city at night, as many as Direct3D 12 |
| Rays by the card and by the shaders | both 12/255 at most from Direct3D 11, on one pixel |
| DLSS, FSR 2 and FSR 3 | as close to the 16-sample picture as on Direct3D 12, within 0.1 dB ([below](#validation-2026-12-28-1)) |
| A texture pack (259 pictures, two and three times larger) | drawn; within 1/255 of Direct3D 11, and with scene effects and rays 28/255 at most, on four pixels |
| Khronos' validation layer over the cases | no complaint about this project's code; AMD's library draws notes about its storage formats |
| Window | six sizes, VSync on and off, MSAA changed, the renderer closed and opened three times: no fault. In the program itself, hidden: `medium`, and DLSS Quality with widescreen |

The largest load of the card in one second was 13%: no whole race was driven at
full speed.


**Linux** (2027-01-01, Debian 13 and Ubuntu 26.04, [TESTS.md](TESTS.md#linux)):
every scene of `tests/render_cases.txt` against OpenGL, both drawn by Mesa with the
processor, Khronos' validation layer on: within the limits. One fault was found
there: triangles that are no numbers, which Vulkan lets a driver skip and the
NVIDIA driver does, cost Mesa's driver `lavapipe` the whole tree of the rays; on
such a driver they are triangles of no size now. **Not run**: any other graphics
card than the RTX 3060.

**Lighting and shading.** In NASCAR Rumble lighting is computed by the game
itself (CPU + GTE) and reaches the GPU as per-vertex colours; the console has
no shaders. By default the engine **does not invent** new lights or shadows
(that would change the original look); the optional [scene effects](#scene-effects)
do, with the camera, depth and sun recovered from the game. What each API improves is how that shading is drawn: 24-bit Gouraud interpolation,
no dithering, perspective (PGXP), higher resolution and real AA. Tone mapping
and colour grading act on the final picture.

**Texture loading.** Textures come from the console VRAM (uploaded by the
game). The GPU renderers batch the VRAM uploads and transfer them once per
frame; reads of the current frame (effects that use the screen as a texture)
use a second VRAM copy that is updated only in the affected region.

**Pixel centres.** The console samples polygons at integer pixel
coordinates. The high-resolution renderers map each output sample back to the
console grid with the same convention (sprites and polygons have different
rules on the real GPU), so edges and texture coordinates line up with the 1×
picture. At 1× the software renderer is pixel-identical to the console in the
unit tests.

## Validation status

The [headless race checks](STATUS.md#native-race-checkpoint) compare
console VRAM at two frames. They can catch changes in geometry, lighting
or dithering that affect those frames. Window scaling, presentation,
post-processing and renderer performance require separate tests.

Version 0.0.5-alpha (2026-12-22): PGXP and widescreen were validated with
screenshots of the software renderer (single-player and two-player races,
menus); the GPU renderers use the same command list and the same 4:3
presentation of menus (`nr_video_frame_rect`), and were built with GCC and
MSVC but not run in a window at first (item 01 of
[STATUS.md](STATUS.md#5-pending-next-steps)). On 2026-12-22 (branch
`claude-features`) each GPU renderer raced in a window with PGXP and
widescreen. OpenGL and Direct3D 10/11/12 were correct; Direct3D 9 drew the 3D
textures corrupted with PGXP, because Shader Model 3 interpolates the
per-primitive attributes (texture page, palette, flags, UV clamp, texture
window) with perspective once the vertices have different `w`. Its
primitive shader now rounds them back to whole numbers; Direct3D 9 then
matches Direct3D 10, and is unchanged without PGXP. Menus and loading
screens on the GPU renderers are still to check (item 01).

Earlier (2026-12-15): every renderer builds on Windows with GCC 16.2,
SDL3 and warnings as errors; the CI builds them too (`windows-gui` job).
Direct3D 9/10/11/12 now detect a lost or removed device when presenting and
the frontend starts the renderer again (or the next one that works); this
recovery has not been exercised on real hardware. The table below is the
validation of version 0.3.0 (Linux and Wine):

| Renderer | How it was tested | Result |
|---|---|---|
| software | native Linux and Wine | race at 4×, 24-bit, bilinear, CRT; 1× identical to the console in the synthetic test |
| opengl | native Linux, Mesa llvmpipe (OpenGL 4.5 core) | intro video, menus and race at 2×/4× with AA; started from the launcher |
| d3d11 | Wine (wined3d on OpenGL/llvmpipe) | race at 2× + AA 4x, 24-bit, filter; started from the launcher |
| d3d10 | Wine | race at 2× |
| d3d9 | Wine | race at 2× + CRT |
| d3d12 | Wine + vkd3d | **not executed**: the test machine has no Vulkan device usable by vkd3d. A creation failure is handled and the engine falls back automatically (verified) |

No renderer was executed on real Windows with a real graphics card for this
release. Wine is a different Direct3D implementation; results on Windows may
differ (please report with the log file).

Known limitations of the enhanced renderers:

- the mask bit ("do not draw over marked pixels", GP0 `E6h`) is honoured by
  every renderer since 2026-12-23: the GPU renderers keep it in the alpha of
  the target and test it in the primitive and copy shaders against the read
  copy, refreshed before a primitive that tests it overlaps what was drawn
  since. The game never turns it on (no `E6h` with a bit set over a whole
  session and a two-player race); to test it, `NR_TEST_MASK=1` turns both
  settings on for everything drawn. At 1× each GPU renderer (OpenGL,
  Direct3D 9/10/11/12, in a window) gave the same pixels as the software one
  at 7 frames of the scripted race, with and without it. At higher internal
  resolutions a pixel's mask is that of its own sample;
- 24-bit with dithering off gives smoother gradients than the console — that
  is the intended enhancement, but it is not the original picture;
- PGXP: a polygon none of whose vertices comes from the projection (2D) is
  drawn like the console; one with some vertices unknown is drawn affine
  unless its known depths agree (see "PGXP");
- widescreen changes what the game computes (the projection): do not use it
  for fidelity tests.

## PGXP

The console's GTE rounds every projected vertex to a whole pixel and the GPU
maps textures without perspective: polygons wobble and textures swim. With
`pgxp = 1` the engine keeps the unrounded projection and gives it to the
enhanced renderers. The console VRAM is not affected (disc test "enhanced
render").

- **Projection cache** (`src/render/pgxp.h`). Every RTPS/RTPT stores the
  precise x, y and depth under the screen coordinate the game will send to
  the GPU. Entries live for four display flips (`NR_PGXP_MAX_AGE`), so a
  frame drawn after the next one was projected still finds its vertices.
  Open addressing never replaces a live entry while there is room. Vertices
  of different depths on the same pixel are all kept, and each polygon takes
  the depths that agree with its other vertices (`nr_pgxp_choose`), rather
  those that a polygon just before it has too (they would not meet, a black
  crack in the sky), and rather all from the same frame.
- **CPU tracking** (`src/psx/pgxp_cpu.c`). Vertices that the game computes
  from projected ones (a billboard corner, a midpoint, a coordinate unpacked,
  moved and packed again) keep their precision through loads, stores,
  shifts, additions and packing, and are added to the cache. A register
  shadow is valid only while the register still holds the value it
  describes, so code that does not report (routine-level natives, HLE) only
  makes it stale. Instruction-level models report like the interpreter.
  Of several vertices on one pixel the CPU gets the one projected last: the
  corners of a puff of smoke are made from its middle right after that was
  projected (since 2026-12-30; before, many got the distance of a wall on that
  pixel). Beside it, a number that looks like an older vertex, such as the size
  of the puff, is a number. The two halves of a word make a vertex only when
  they are written close together (`NR_PGXP_PAIR`): a word of the stack once
  written by halves for something else stayed out of step for ever, and the
  glow of a lamp lost corners.
  Vertices are found by value, so three rules keep other numbers out (since
  2026-12-28): a word between -65536 and 65535 is never a vertex (loop
  counters became "vertices" after one landed on pixel 0,0), two plain
  integers written to a word do not take the depth left there by an earlier
  vertex, and a derived vertex expires with the one it comes from (a 2D
  corner copied every frame stayed for ever). Before, most derived vertices
  were false: some 2D pictures were bent or moved (a dark wedge in the cup
  selection, the second player's HUD drawn away from its place in split
  screen).
- **Recorder** (`src/psx/gpu.c`). A polygon with its three vertices found
  gets precise positions and perspective-correct texturing. With only some
  found, it keeps the precise positions within one pixel of the integer
  ones, and gets a depth estimated from the known vertices when they agree
  within 20 %; otherwise it is affine like on the console. Lines get precise
  ends. A blended polygon among the 3D of which nothing is known goes with the
  one it touches (a bolt of lightning): with widescreen it was taken for a part
  of the HUD.
- **2D over the 3D**. The HUD is drawn after the last projected polygon of
  a frame. Thousands of pixels are projected every frame, so a HUD vertex
  sometimes falls on one by chance: everything drawn after the last
  projected polygon is drawn where the game placed it.

Measured on the 5 600-frame single-player race (`--pgxp`, 2026-12-30):
1 413 734 polygons precise (446 072 after choosing among same-pixel depths),
544 partial (333 with an estimated depth; 792 and 552 before the vertex read
last and the halves kept in step), 107 973 vertices built by the CPU (2.50
million before the three rules above, nearly all false), no entry replaced for
lack of room. Measured earlier: 99.87 % of the textured 3D area is drawn with
precise positions and perspective. The log prints these figures on exit.

Cost: a presence filter (one byte per hash) lets most lookups miss without
touching the table, lookups scan only as far as the stores of the live
generations went, and the CPU tracking runs only for the instructions it
follows. The same race takes 33.2 s with PGXP against 25.1 s with the
enhanced renderer alone (about 1.5 ms per frame on the test machine, 2026-12-28; 48.3 s
before these optimisations). On 2026-12-30, on a quarter of the processor and
at 2x, 45 s against 37 s: the same 1.4 ms. Widescreen alone uses the same cache and costs
the same.

## Widescreen

With `widescreen = 1` the picture is 16:9 (the `aspect` setting is forced to
16:9):

- **3D**. While 3D is shown the GTE projection is narrowed to 3/4
  horizontally: the game draws a 4:3 frame that holds a 16:9 field of view,
  and the window shows it at 16:9.
- **HUD**. 2D drawn in a 3D frame is narrowed by 3/4 around the screen
  centre, so the speedometer, map and texts keep their proportions. A
  backdrop or a fade that covers at least 90 % of the width is kept.
- **Rear-view mirror** (R1). A small drawing area with a camera of its own, 112 of
  the 320 pixels wide. What the GTE projects into it is narrowed around its
  middle like the rest, and the area is narrowed with it (`ws_mirror` in
  `src/psx/gpu.c`): the mirror shows what it shows at 4:3, in the size it has
  there. Up to 2027-01-01 the area stayed: the mirror took a third more of the
  width (597 pixels of 1707 in place of 448) and stood out of its frame,
  whose sides were narrowed.
- **Billboards**. A rectangle placed at a projected position among the 3D
  (a tree, a particle, an item) keeps its place (the projection already
  moved it) and is narrowed around its own centre.
- **Menus**. A frame with fewer than 16 projected polygons whose 2D covers
  90 % of the screen (menus, loading screens, movies; measured on a 40×30
  grid, so overlapping pieces count once), or half of it after a second
  without 3D, is shown at 4:3 with bars at the sides, and the GTE is not
  narrowed meanwhile, so 2D that the game places with the GTE stays in
  place. A frame with neither (the same frame shown twice by a 30 fps game,
  or a panel drawn over the 3D in a vblank of its own, like the race
  results, where the 3D and the panel take turns) keeps the last choice.
  Fixed on 2026-12-22: the race results panel switched between 16:9 and
  4:3 every other vblank (the panel's pieces overlap and counted 112 % of
  the screen while covering under half of it).
- **Menus with a model** (car, cup and track selection). 3D whose vblank also
  has opaque 2D over 90 % of the screen, behind the model or around it, is a
  menu and is shown at 4:3 as well; in a race the opaque 2D is the HUD (under
  1 % for one player, 4 to 7 % in split screen), and fades are not opaque.
  The drawing of a menu may take two vblanks, the first with the model alone,
  so 4:3 ends only after three 3D vblanks in a row without that picture.
  Fixed on 2026-12-28 (reported by the user, seen in a recording): these
  screens were shown at 16:9 with the menu narrowed piece by piece, and every
  90 vblanks one triangle of the background was taken for 3D and not
  narrowed, so the logo and the arrow next to the cars jumped to the right
  for two pictures; in the cup selection the thumbnails and names did too.
- **Proportion**. Widescreen needs a 16:9 picture: with `video.widescreen =
  1` the engine shows 16:9 whatever `video.aspect` says (a 4:3 picture
  squeezed the wider view) and opens a 16:9 window; in the launcher,
  choosing 4:3 or Stretch turns widescreen off.
- **Edges**. The game also tests points in camera space against its own
  4:3 view, which the GTE narrowing does not touch, so terrain and objects
  at the left and right edges were dropped (holes showing the sky). The
  camera setup (`80016A50`) copies two shift values and a sphere margin from
  the active lens to `800AFA30`; the object and terrain-sector sphere tests
  read them there and the terrain vertex outcodes read the scratchpad copy.
  An observer (`src/native/widescreen.c`) replaces them, while the GTE is
  narrowed, with those of a view at least 4/3 wider. The test can only
  multiply by a sum of two powers of two, so the race camera keeps
  everything up to about 20 pixels past each edge, where the GPU clips it
  (about 1 % more primitives). Native routines read the same values. No game
  code or lens data is changed.
- Widescreen changes what the game computes (the projection, the view tests
  and, through the extra drawing, the pace): a scripted race diverges from
  the 4:3 run, so it is not used for fidelity tests.

Measured on the same race (`--pgxp --widescreen`, 2026-12-30): 528 frames
shown at 16:9, 2 189 at 4:3 (menus, selection screens and loading), one switch
between them in the whole run (the start of the race), 33 247 HUD primitives
and 10 898 billboards narrowed; two players: one switch as well; no holes at the edges (29.5 % of the pixels in the outer eighths
filled in compared with the 4:3 view tests, and a test 4.5 times as wide
adds nothing).

## Anti-aliasing: SSAA and MSAA

**SSAA** (supersampling, the "Anti-aliasing (SSAA)" row, `video.antialiasing`
2/4/8/16) is implemented on every renderer: each pixel is drawn several
times and averaged, which smooths polygon edges and textures. Its limit
comes from the GPU memory (see "Memory limit" above).

**MSAA** (multisampling, "Anti-aliasing (MSAA)", `video.msaa` 2/4/8; since
2026-12-23) smooths only polygon edges (not textures) and is cheaper than
SSAA; the two combine. GPU renderers (OpenGL, Vulkan, Direct3D 9/10/11/12): the
high-resolution VRAM target is multisampled, and every time the replay needs
to read it (a texture drawn from VRAM, a VRAM copy, the mask bit test, the
displayed area) the region is resolved (samples averaged) into the read copy:
Direct3D 9 and OpenGL with a blit (`StretchRect`, `glBlitFramebuffer`),
Direct3D 10/11 with a small shader that reads the samples
(`Texture2DMS`), Vulkan with `vkCmdResolveImage`, Direct3D 12 with
`ResolveSubresourceRegion` (the VRAM pipelines of both are rebuilt for the sample count). Each renderer takes the
largest count up to the setting that the device offers, and runs without
MSAA (with a message) when the multisampled VRAM does not fit in memory. The
software renderer ignores it.

**FXAA** (`video.fxaa`, `--fxaa`; since 2026-12-23) smooths the edges of the
finished picture at the internal resolution: the engine's own implementation
of Timothy Lottes' method (NVIDIA), written from its published description
(`src/render/fxaa.c`, the same steps in the GPU shaders). Every renderer,
software included; it runs first, before tone mapping, scaling, FSR 1.0 /
CAS and the screen effects. Its thresholds leave the console's dither alone;
like any FXAA it also softens the edges of the HUD and other 2D, which the
console draws into the same frame. On the scripted race the GPU renderers
match the software one within 17/255 (149 of 76,800 pixels differ by more
than 1/255).

**The other methods** (2026-12-23):

| Method | State |
|---|---|
| SSAA, OGSSAA | done: the supersampling above is an ordered grid (2×1, 2×2, 4×2, 4×4) |
| MSAA | done (above) |
| FXAA | done (above) |
| SMAA, MLAA | SMAA done on 2026-12-27 (`scene.smaa`): own implementation of the three steps; the blended areas are computed instead of read from the reference's tables |
| CMAA | not done: Intel's CMAA 2 is written for compute shaders, which Direct3D 9 and OpenGL 3.3 lack |
| TAA, TSR | done on 2026-12-27 (`scene.taa`): motion from the camera and from the matrices each car is drawn with; TSR builds a picture of twice the resolution |
| TXAA | not possible: NVIDIA's proprietary library, discontinued |
| CSAA, EQAA | not done: vendor modes of MSAA (NVIDIA up to Kepler, AMD); current NVIDIA cards do not offer CSAA, so it could not be tested here |
| DEAA | not done: it needs the distance from each pixel to the edges of its triangle, stored by the rasteriser in an extra target, then a post pass |

### What the launcher shows

The launcher offers only what the running build, the graphics card and the
renderer can do. DLSS and FSR 2/3/4 appear in builds made with the vendors'
declarations, on Direct3D 12; a choice whose library is not in the folder is
marked. AMD FSR 1.0 and CAS appear only in builds made with AMD's code, and
the Steam Audio engine only when its library is next to the programs.
Developers can show every row with the environment variable
`NRLAUNCHER_SHOW_PREPARED=1`. The settings in `nrengine.ini` and on the
command line are the same in every build (and ignored where there is no
code).

## Texture filters

The console's textures are small: one texel of a car is 4 to 8 pixels wide on a
screen of today. Three ways to fill them:

- **nearest**: squares, as on the console.
- **bilinear**: soft; lettering and the HUD get blurred stairs.
- **edges**: photographs as soft as with bilinear, and clean curves instead of stairs
  wherever two colours meet: letters, logos, lines of the road, the map, the
  speedometer, the outline of trees.

`edges` is this engine's own design (`src/render/edgefilter.h`, and the same in
the shaders). Between four texels it finds the diagonal that a line of the
picture runs along, from the twelve texels around, and interpolates in the two
triangles on its sides (data-dependent triangulation, D. Su and P. Willis, 2004).
Then it weighs how much of the surroundings looks like each of the four
colours, with a cubic spline over sixteen texels, and sharpens the step between
colours that are unlike until it is one pixel wide. Like colours share their
weight, so gradients stay gradients. All of it is continuous from texel to texel. A
letter that fills its rectangle looks beside it in its page: where nothing is
there, its corners are round as well.

It works on OpenGL, Vulkan, Direct3D 10, 11 and 12 and in the software renderer;
Direct3D 9 draws it as bilinear (Shader Model 3 has no room for it). Cost, with
the card kept at a low clock: about twice the time of bilinear for the whole
frame at 4x (9 ms against 4 to 7). Where pixels are larger than texels it turns
into plain interpolation, or into the anisotropic filter when that is on.

## Films

The films of the game (24 bits, MDEC) come in blocks of 8×8 pixels with their
colour at half the width and height. `film_smoothing` (`src/render/film.c`, on
the processor, so the same on every renderer) spreads the colours between their
centres, each pixel leaning towards the ones whose brightness is like its own, and
turns the small steps at the borders of the blocks into slopes of four pixels.
Larger steps belong to the picture and stay.

## Television

`post_fx = crt` was written again on 2027-01-01. In linear light, the beam draws
each line of the console as a round spot that grows with its brightness: dark
places show the gaps between the lines, bright ones close them. The phosphors
stand in stripes of one pixel. Lines and stripes give back the light they take,
so the picture is as bright as without them (measured: within 6%).

## Compared with DuckStation

On 2027-01-01 both drew the same moments of the same race
(`scripts/picture_compare.py`, [TESTS.md](TESTS.md#the-same-pictures-from-another-emulator-picture_comparepy)),
at 1280×960 from 4× internal resolution, DuckStation 0.1.13381 with Vulkan, 24-bit colour
and PGXP; and the main menu, the choice of vehicle and the films.

| | DuckStation | This engine before | Now |
|---|---|---|---|
| Geometry, perspective of textures and colours | PGXP; a stray black line in the city at night | the same, without the line | the same |
| Soft textures | bilinear: the same picture | bilinear | bilinear |
| Lettering, logos, lines on the road | xBR: clean curves, but photographs turn into patches of paint | stairs | `edges`: clean curves, photographs stay photographs |
| HUD, map, speedometer | xBR: clean | stairs | as clean |
| Letters of the menus and of the HUD | stairs also with xBR: each is a picture of its own | stairs | clean |
| Films | smoothing of blocks and of colour | none | the same result |
| Fitting to the window | Lanczos among others | bilinear, sharp bilinear, FSR 1.0 | Lanczos too |
| Television | several shader packs | dark and coarse | written again |
| Light, shadows, reflections, rebuilt geometry, upscalers | not in the emulator itself | yes | yes; dark paint no longer reflects the sky like glass |

Nothing of DuckStation's code is in this engine: its licence allows neither
changed versions nor works made from it. The comparison showed what to
aim at; the methods are older than either program and are named above, and the code
was written for this engine before the shaders of its filters were looked at.
Not followed: its many other filters (MMPX, JINC2, Scale2x and so on), because one
that serves both photographs and lettering needs no choice; and its shader packs.

## Anisotropic filtering

"Anisotropic filtering" (`video.anisotropy` 2/4/8/16) keeps textures sharp on
surfaces seen at a steep angle, such as the track far ahead. The engine
decodes PlayStation textures (palette/CLUT) from VRAM in the shader and
filters them there, so the GPU's own anisotropic sampler cannot be used; it
is done in the shader with several bilinear taps along the axis of the
texture footprint. It applies only to 3D polygons with a texture
filter (`video.texture_filter = bilinear` or `edges`), on the GPU renderers (OpenGL,
Direct3D 9/10/11/12). The launcher shows the row only in that case.

## Scene effects

`src/render/scenefx.c` (the chain), `scenefx.fx` (the shaders, written once
for GLSL and Shader Model 3/4/5; run `scripts/gen_scenefx.py` after a change),
`src/render/scene_settings.c` (every `[scene]` key and the quality levels).
GPU renderers only; they turn PGXP on by themselves.

The console has no depth buffer, camera or lights. They are recovered, read
only, in `src/app/scene_track.c`: depth from the PGXP vertices, scaled to world
units; the camera and the cars from RAM ([RAM_MAP.md](RAM_MAP.md)); the sun
from the light matrix the game loads to shade the cars. Each frame the 3D is
drawn a second time into a buffer with depth, normal and previous position,
the passes run on it, and the HUD is drawn over the result. The VRAM target
keeps the plain picture. The track's own mesh casts shadows from outside the
view, and `src/app/scene_light.c` bakes its light with rays on the CPU.

Limits: screen-space reflections and SSGI see only what is on screen (the
probe and the rays do not have this limit); surfaces are guessed from the mean
colour of their texture; weather does not change the grip.

### The 3D built again

`src/app/scene_geom.c` reads the track and the models from the emulated RAM
([FORMATS.md](FORMATS.md#in-memory-the-track-and-the-models-v)) every frame
and draws them instead of the console's triangles that show the same. Nothing
is written to the RAM or the VRAM, and nothing is stored on disk.

- **Depth buffer** (`depth_buffer`): 32-bit float (24-bit on Direct3D 9),
  larger = nearer. The backdrop is drawn first without it, then everything
  solid, then what lies on it (shadows, marks); the effects of the game come
  over the lit picture (below). 2D sprites among the 3D take the depth of what
  the console drew just before them.
  The picture is drawn at the internal resolution times SSAA; MSAA does not
  apply to it. Texture sizes are chosen by distance from the game's own four.
- **Effects of the game** (flames, smoke, the shock wave, the shield, the
  protection of the tyres, the tornado; since 2026-12-30). They are drawn over
  the lit picture, mixed as on the console (`draw_effects`, programs `show` and
  `effect`): they are light and smoke already, and with the scene they got the
  shadows and the haze of what is behind them. What they add is not brightened
  by the automatic exposure.
  - Puffs of smoke and fire (what the game's emitters draw, at `8003C19C`) have
    a place of their own and are compared by distance, a little nearer than
    they are so that the ground does not cut them. So does the funnel of the
    tornado, a model of the game without normals (`ghost_body`): ours covers
    half of what is behind it and then adds or takes the light the console
    does. The puffs keep the order the console draws them in (`keep_order`).
  - What belongs to a car is made for a console without depth: the ring of the
    shock wave dips under the road, a flame stands in the middle of a car.
    Compared by distance it was cut up. A second depth buffer holds, for every
    pixel, which of the console's solid triangles came last, and such an effect
    shows where none came after it.

  What a prize places with a car's transform is told from the car by its
  picture, and the look the game gives a car while a prize works (the shield
  makes its faces blended) is taken over in the same picture. Motion blur, TAA, the
  upscalers and the automatic exposure know where effects are (`mask`), so
  they stay sharp, leave no trail and do not darken the picture after a flash.
- **Backdrop** (`nr_scene_geom_backdrop`): the triangles before the first one
  that has a picture of the track and lies on its vertices.
- **Camera**. The console rounds the camera to 16 units (2.4 cm) before it
  places the world, but not the cars; our geometry is drawn from the real place.
- **Models around the camera** (a replay drives a car through it): only the
  faces the console drew.
- **Curved models and track** (`models`, `terrain`; `src/render/tess.c`):
  curved PN triangles, split until the error is under half a pixel. An edge
  bends only where both faces agree on its normals, and both use the same new
  vertices, so no cracks open. A new vertex starts on the straight edge and
  moves to its place while the camera comes nearer. Distant cars use the most detailed model.
- **Wheels of distant cars** (`add_wheels`). From about 41 m on the game draws a
  car with a body that has the wheels painted on, and places no others. Ours keeps
  the body from near by, where they are missing: they are put where they sit at
  rest, read from the record of how the car drives ([FORMATS.md](FORMATS.md#in-memory-the-track-and-the-models-v)), and
  roll with the way the car goes. Up to 2027-01-01 cars lost their wheels there.
- **Relief**: noise up to 11 cm on rock, 4.5 cm on soil and grass, none on
  the road, on buildings or on edges other parts may touch.
- **Cars on the new ground**: the physics keeps the game's ground. The
  difference under the four wheels (under 5 cm where cars drive) moves and
  leans the drawn car and its wheels, softened over a few frames.
- **Grass**: blades within 30 m on pictures that are green and that the
  computer's cars do not drive on.
- **Marks** (`decals`): tyre marks from the slip and braking of every car (the
  last 4,096 pieces), cut to the ground; `full` adds cracks, stains and
  patches made by the engine (`src/render/wear.c`), the same places each race.
- **Reflection probe** (`reflection_probes`): six 128-pixel pictures around
  the player's car, two redrawn per frame, plus a blurred copy.
- **Ray tracing** (`rt_*`; `src/render/rtgeo.c`): the pixel shaders walk a tree
  of boxes kept in textures, so no RTX card or extra library is needed.
  Shader Model 3 has no integers: not on Direct3D 9. On Direct3D 12 the ray
  tracing units of the card do that work where it has them (`rt_dxr`, on by
  default; below). Sun shadows (1, 2 or 4
  rays), ambient light with one bounce (1, 2 or 5), reflections where the
  screen has nothing to show (1). The rays see the uncurved meshes.
- **Shadows on the curved ground**. What throws shadows, in the shadow maps and
  for the rays, is the game's flat ground. The drawn one lies up to 43 cm above or
  below it, and by an amount that changes with the distance, because the curve
  goes back to flat at 90 m. So every vertex keeps how far it is from the flat
  triangle (`nr_xvtx.rise`), the scene buffer carries it beside the class of
  the surface, and the light is asked for at the flat place. Up to 2027-01-01 a
  ray began 35 cm further on, which was not enough where the sun falls flat: patches of
  shadow came and went on the rocks between 40 and 90 m.

**DXR** (`rt_dxr`; "rays by the card" in `src/platform/win32/vb_d3d12.c`): one
tree per mesh, built once, and one over the cars and objects, built every
frame. The same pixel shaders then ask them with ray queries (DXR 1.1, Shader
Model 6.5) in place of the walk of their own; everything around it is shared,
so the picture is the same. It needs Windows 10 2004 or later and a card with
DXR 1.1 (made for GeForce RTX, Radeon RX 6000 and later, Arc; tried on an RTX
3060). Without them the log says `rays traced by shaders` and nothing else
changes. Windows has no compiler for Shader Model 6, so these programs come
compiled in `d3d12_dxil.h` (after a change to `scenefx.fx`:
`scripts/gen_dxr.py`; the test `scene` fails when they are out of date).

About 16,000 triangles per frame with everything on; the detail is lowered
above 26,000. The work is spread over up to 8 threads.

A cut of the camera starts everything that adds up over several pictures again
(TAA, upscaler, exposure, light around the sun). The rays around the sun and the
flare follow over some pictures, so a post before the sun does not switch them
off and on, and at night, where the light of the track stands low over the
horizon like a sun, they are weak.

Dynamic resolution (`scene.dynamic_resolution`) lowers the internal
resolution one step when a quarter of the frames of a second are late because
of the drawing. Frames late because of the emulation leave it alone.

### Techniques and their state

| Asked for | State |
|---|---|
| SSAO, SSGI, global illumination | done: `ao`; one bounce in screen space |
| Light baking, light probes, irradiance | done: `baked_light`, sky visibility traced on the CPU per point and kept (no colour) |
| Cascaded shadow maps, soft shadows, PCSS, contact shadows | done: `shadows`, `contact_shadows` |
| Screen-space reflections, wet surfaces, water | done: `reflections`, `weather = rain`; water only where the texture is blue |
| Physically based highlights, roughness, clear coat, light through leaves | done: `materials`; roughness per kind of surface, no maps |
| Normal maps, height, detail, triplanar mapping, procedural noise | approximated: relief from the brightness of the texture, noise detail near the camera |
| Fog, volumetric light, light shafts, god rays, clouds | done |
| HDR sky and image-based light | done: `sky`, in reflections and in the colour of the fog |
| Rain, snow and its accumulation, particles | done: `weather`, drawn by the shaders |
| TAA, TSR, SMAA, FXAA, MSAA, SSAA, FSR 1.0 | done |
| Motion blur, depth of field, bloom, lens flare and dirt, chromatic aberration, vignette, grain, heat haze, camera shake, automatic exposure, colour tables | done |
| Anisotropic filtering, dynamic resolution, draw batching, culling of what is off screen | done |
| Synthesised sound | done: rain and wind |
| DLSS, FSR 2, FSR 3, FSR 4 | done on Direct3D 12 with the vendor's library, which the player supplies ([below](#temporal-upscalers-dlss-fsr-2-fsr-3-fsr-4)); FSR 4 not tested |
| Frame generation, XeSS | not done |
| Ray-traced reflections, shadows and global illumination | done: `rt_*`, in pixel shaders or by the card (DXR on Direct3D 12, ray queries on Vulkan) |
| Reflection probes | done: `reflection_probes`, one around the player's car |
| Tessellation, displacement, terrain, levels of detail | done on the processor: `models`, `terrain`, `draw_distance` |
| Vegetation, decals | done: `grass`, `decals` |
| Virtual shadow maps, distance field shadows, planar reflections | not done: the cascades, the probe and the rays cover them |
| Parallax and relief mapping | not done: the textures carry no height |
| Mesh shaders, virtual geometry and textures, GPU-driven drawing, instancing, variable rate shading, checkerboard | not done: some 16,000 triangles per frame at most |
| Impostors, morph targets, trim sheets, hair, cloth | not done: nothing in the game asks for them |

### Validation (2026-12-27)

Windows 10, GeForce RTX 3060; Copper Canyon and three more tracks (city at
night, hills, beach):

| Check | Result |
|---|---|
| Effects off against the build before them | identical pixels: 24 frames (race, results; Direct3D 9/11/12, OpenGL; mask bit test) |
| `high` with every option of the 3D and the probe, against Direct3D 11 | Direct3D 10 identical, Direct3D 12 within 1/255, OpenGL and Direct3D 9 within 8/255 |
| The same with the three kinds of rays | Direct3D 10 identical, Direct3D 12 within 1/255, OpenGL within 6/255 |
| Rays by the card (DXR) against the shaders, Direct3D 12 | within 1/255 on Copper Canyon, 4/255 on the hills (single pictures; whole runs of fields [below](#validation-2026-12-28)); the shaders give the same pixels as before DXR on Direct3D 11, 12 and OpenGL |
| Cost of the passes with rays, both ways in the same frames, 960×720 | with DXR 2.0 (`low`), 2.2 (`medium`) and 2.5 (`high`) times less, the tree of each frame included. Measured with the card held under 25% of its time, so only the ratio counts |
| The view traced by rays against the drawn one (`NR_SCENE_DEBUG=11`) | the same scene, cars, wheels and textures included |
| Console VRAM | the golden checksums are unchanged |
| Processor time per frame the game draws, 960×720 | `high` 0.9 ms geometry + 2.6 ms effects; `ultra` 3.7 + 3.9 ms |
| Drawing with the wait for the graphics card, `high` with relief and distance, 960×720 | 10.5 ms; with the three kinds of rays 11.7 (`low`) to 14.9 ms (`high`) |
| Pace | the console's with `ultra` and the three kinds of rays on Direct3D 11 and 12 (Ryzen 7 5700X, nothing else running; with test programs running beside it, 0.7 of it); the rays add about 2 s of start on Direct3D (shaders) |
| Direct3D 12 under Microsoft's debug layer | no messages: one and two players, `ultra` with rays, MSAA 8x with dynamic resolution, FSR 1.0; DXR with one and two players, rain, and its trees thrown away and rebuilt every 7 frames |
| Draw calls without effects | 674 to 390 per frame in the race, 941 to 354 in the last part of another |

### Validation (2026-12-28)

`nr_render_check` ([TESTS.md](TESTS.md#renderers-against-each-other-nr_render_check)),
960×720 (widescreen 1280×720), GeForce RTX 3060. Largest difference to Direct3D
11 over all the fields drawn (8 to 24 per scene), in steps of 255, and in
brackets how many pixels (of 691,200) differ by more than 8 in the worst
field; without brackets, none. "—": not in that scene.

| Scene | Direct3D 10 | Direct3D 12 | OpenGL | Direct3D 9 |
|---|---:|---:|---:|---:|
| 3×, console look | 0 | 0 | 0 | 2 |
| 3×, 24-bit, filter, PGXP | 0 | 0 | 2 | 191 (1) |
| the same with SSAA 4x | 0 | 0 | 6 | 32 (3) |
| the same with MSAA 4x | 0 | 1 | 14 (1) | — |
| widescreen | 0 | 0 | 1 | 2 |
| `high` | 0 | 1 | 61 (5) | 60 (3) |
| `high` with rain | 0 | 1 | 53 (6) | 52 (4) |
| `ultra` | 0 | 2 | 24 (6) | 10 (2) |
| `ultra`, three kinds of rays | 0 | 5 with DXR, 2 without | 23 (7) | — |
| `ultra`, two players, rays | — | 1 | 18 (2) | — |
| `ultra`, pause menu | — | — | 11 (2) | 6 |
| the 3D built again, rays, city at night | — | 10 (6) | 12 (3) | — |
| the 3D built again, probe, hills | 0 | 8 | 18 (5) | 32 (18) |
| the 3D built again, rays, beach | — | 6 | 46 (4) | — |

- The few pixels above 8 lie on edges of polygons and texels, which the APIs
  round differently.
- DXR against the shaders, both on Direct3D 12, `high` rays with every option
  of the 3D: within 7 of 255, no pixel above 8.
- With the effects off, Direct3D 12 gives the pixels of Direct3D 11 (within 1
  with MSAA): its new root signature for DXR shows no difference there.

### Validation (2026-12-30)

The same check after the work on the game's own effects and on PGXP, each case
in a process of its own, Vulkan included: 20 of 20 scenes within their limits,
and the same numbers in two runs. Read like the table above.

| Scene | Direct3D 10 | Direct3D 12 | OpenGL | Vulkan | Direct3D 9 |
|---|---:|---:|---:|---:|---:|
| 3×, console look | 0 | 0 | 0 | 0 | 2 |
| 3×, 24-bit, filter, PGXP | 0 | 0 | 2 | 1 | 191 (1) |
| the same with SSAA 4x | 0 | 0 | 6 | 0 | 32 (3) |
| the same with MSAA 4x | 0 | 1 | 1 | 1 | — |
| widescreen | 0 | 0 | 1 | 1 | 2 |
| `high` | 0 | 1 | 29 (10) | 19 (1) | 21 (5) |
| `high` with rain | 0 | 1 | 26 (6) | 26 (4) | 26 (2) |
| `ultra` | 0 | 22 (1) | 2 | 7 | 7 |
| `ultra`, three kinds of rays | 0 | 19 (1), with and without DXR | 10 (1) | 6, with and without ray queries | — |
| `ultra`, two players, rays | — | 1 | 18 (2) | 4 | — |
| `ultra`, pause menu | — | — | 2 | 5 | 2 |
| the 3D built again, rays, city at night | — | 14 (29) | 13 (6) | 14 (27) | — |
| the 3D built again, probe, hills | 0 | 1 | 18 (5) | 9 (1) | 32 (9) |
| the 3D built again, rays, beach | — | 35 (3) | 38 (9) | 35 (4) | — |
| HUD apart (FSR 1.0, CAS; one player, two players, pause) | 0 | 0 | 3 | 3 | 33 |

- `high` rays with every option of the 3D, against the shaders on Direct3D 12:
  DXR within 8, Vulkan within 21 (2 pixels above 8).
- The tornado, seen beside a bridge with every effect on: OpenGL within 6 of
  Direct3D 12, Vulkan within 19 (12 pixels of 409,920 above 8); Direct3D 9 has
  no rays, so its light differs.

### Validation (2027-01-01)

`tests/track_cases.txt` ([TESTS.md](TESTS.md#every-track-teststrack_casestxt)):
every track of the game for the first time, two moments of a driven race on each of the 21, 640×480 at
3×, preset `high`, the 3D built again, probe, three kinds of rays. 42 of 42
within their limits:

| Against Direct3D 12 | Largest difference (of 255) | Pixels of 307,200 above 8, at most |
|---|---:|---:|
| Direct3D 11 | 18 | 4 |
| Vulkan | 20 | 3 |
| OpenGL | 43 | 5 |

The new scene `mirror` of `tests/render_cases.txt` (the rear-view mirror with
`ultra`): all six renderers within their limits.

The picture filters, against Direct3D 11 at 480 lines (five renderers for `edges`,
six for the others), and OpenGL against Vulkan on Linux without a graphics card:

| Scene | Largest difference (of 255), pixels above the limit | On Linux |
|---|---|---|
| `edges` | OpenGL 48 (1 pixel), the others 1 | 2 |
| `edges_scene` (with `ultra`) | 18 (3) | 20 (3) |
| `lanczos` | 21 (1) | 15 (1) |
| `lanczos_small` (8× in a small window) | 4 | 1 |
| `crt` | 3 | 3 |

## Temporal upscalers: DLSS, FSR 2, FSR 3, FSR 4

The 3D is drawn small and the vendor's library makes the large picture out
of it and of the pictures before, with the depth and the motion of every
pixel. The HUD does not go through it: it is drawn over the result, as sharp
as the console's pixels allow ([below](#the-hud-apart-from-the-3d)). They run
on the **Direct3D 12** and **Vulkan** renderers. On Linux only DLSS exists, on
Vulkan: AMD makes its library for Windows.

| Upscaler | Graphics cards | Modes (part of the lines drawn) |
|---|---|---|
| NVIDIA DLSS | GeForce RTX and RTX professional (RTX 20 and newer) | Native (DLAA), Quality 0.67, Balanced 0.58, Performance 0.5, Ultra Performance 0.33 |
| AMD FSR 2 | any | Quality 0.67, Balanced 0.59, Performance 0.5, Ultra Performance 0.33 |
| AMD FSR 3 | any | Native AA and the modes of FSR 2 |
| AMD FSR 4 | Radeon RX 6000 to 9000 (RDNA 2 to 4) and the Ryzen with the same graphics; AMD's library decides | Native AA and the modes of FSR 2 |

### The library is the player's

The engine carries nothing of NVIDIA's or AMD's. A build made with their
declarations (`-DNR_DLSS=ON`, `-DNR_FFX=ON`, see
[BUILD.md](BUILD.md#nvidia-dlss-and-amd-fsr-234)) loads the library from the
folder of `nrengine.exe`, and **the player puts it there**:

| File | For | Where it comes from |
|---|---|---|
| `nvngx_dlss.dll` | DLSS, both renderers | NVIDIA's DLSS SDK, [github.com/NVIDIA/DLSS](https://github.com/NVIDIA/DLSS), folder `lib/Windows_x86_64/rel` |
| `libnvidia-ngx-dlss.so.<version>` | DLSS on Linux | the same, folder `lib/Linux_x86_64/rel` |
| `amd_fidelityfx_upscaler_vk.dll` | FSR 2, 3 and 4 with Vulkan | as the next one |
| `amd_fidelityfx_upscaler_dx12.dll` | FSR 2, 3 and 4 with Direct3D 12 | AMD's FSR SDK 2.x, [github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK), folder `Kits/FidelityFX/signedbin` |

Their licences are the player's to accept. Without the file the launcher
marks the choice, and the game says so on the screen, draws without the
upscaler and goes on. DLSS also needs the NVIDIA driver, which starts it.

### Settings

`video.upscaler = off | dlss | fsr2 | fsr3 | fsr4`,
`video.upscale_mode = native | quality | balanced | performance |
ultra_performance`, `video.dlss_model = default | k | l | m` (the network
DLSS uses; `default` leaves it to NVIDIA).

The size of the 3D follows the window: the internal resolution is the
smallest whole multiple of the console's 320×240 that is not below the
mode's part. Quality in a 1280×960 window needs 640 lines, so it draws 720.
Native keeps the size and only smooths the edges. The row of the internal
resolution, supersampling, MSAA and FSR 1.0 are left out while an upscaler is
on; CAS, the scene effects, the screen effects and widescreen work with it.
With **FPS counter** on, a second line tells which library runs and the two
sizes. In split screen each player's view is upscaled by itself, and so is the
rear-view mirror (R1).

A picture that was drawn for the console has few details to win back. What
the upscalers give here is smooth, steady edges and distant scenery for less
work of the card than the same picture drawn large.

### Not done

- **Frame generation** (DLSS 3/4 and FSR 3/4). `video.frame_gen` is read and
  turned off. It needs the vendors' other libraries and a presentation of its
  own, and the game's pace of 20 to 30 pictures a second is below what both
  vendors ask as a start.
- DLSS on Direct3D 11, and FSR 2/3/4 on Linux: AMD's Vulkan library is a
  Windows DLL.
- DLSS 1.0 (one network per game, never public) and Ray Reconstruction.
- XeSS (Intel's SDK).

### How it works

`src/render/upscale.c` holds the rules (which card, which size),
`src/platform/upscalers.c` talks to the libraries, and
`src/render/scenefx.c` makes what they ask for: the 3D without the HUD in
linear light, the depth, the motion in pixels and the shift of the picture,
a different one for every frame, that lets several pictures add up to a finer
one. The upscaler takes the place of the engine's own TAA/TSR, before the
lens effects. A cut of the camera, a new race or a change of size starts the
history again.

### Validation (2026-12-28)

GeForce RTX 3060, driver of the machine, DLSS 310.9.16, FSR 2.3.4 and 3.1.6
(SDK 2.4.0). `nr_render_check` with `tests/upscale_cases.txt`
([TESTS.md](TESTS.md#renderers-against-each-other-nr_render_check)): the 3D is
drawn at 320×240 and enlarged to 640×480 (Performance), and compared with the
same moment drawn at 640×480 with 16 samples per pixel. Higher is closer.

| Moment | DLSS | FSR 3 | FSR 2 |
|---|---:|---:|---:|
| Paused race (nothing moves; 70 fields) | 36.0 dB | 30.9 dB | 29.6 dB |
| Race (40 fields) | 28.8 dB | 26.1 dB | 25.5 dB |
| Race in split screen | 29.9 dB | 27.1 dB | not run |

**The rear-view mirror (2027-01-01).** While R1 is held the game draws a second
small view, 112×42 pixels, in a frame list of its own. Up to 0.0.5 it shared
what an effect remembers from picture to picture with the player's view: DLSS
and FSR were made again twice per picture, with an empty history each time, and
TAA and the exposure began anew. Each mirror has its own memory now
(`LANES` in `src/render/scenefx.c`). Measured over 40 fields with the mirror on:

| With the mirror | DLSS before | DLSS now | FSR 3 before | FSR 3 now |
|---|---:|---:|---:|---:|
| Closeness, Direct3D 12 | 27.87 dB | 28.88 dB | 26.09 dB | 25.64 dB |
| Time per 3D frame, Direct3D 12 | 13.1 ms | 7.2 ms | 24.5 ms | 6.3 ms |
| Time per 3D frame, Vulkan | 11.2 ms | 6.8 ms | 17.8 ms | 5.7 ms |

(FSR 3 without a history gives back the picture enlarged, which is a little
closer in motion, as said below, but flickers.)

The numbers are those of Direct3D 12; Vulkan gave the same within 0.1 dB.
Again on 2026-12-30, with the effects of the game over the lit picture: DLSS
36.1, 28.7 and 29.8 dB, FSR 3 31.0, 26.1 and 27.1 dB, FSR 2 29.6 and 25.6 dB.

In an earlier run of the same kind the plain picture enlarged gave 28.7 dB
in the pause and 27.9 dB in the race, and the engine's own TSR 24.8 dB in
the race. So the upscalers win clearly where the picture holds still, DLSS
also in motion; FSR in motion is smoother than the plain picture but not
closer to the reference. With the shift or the motion given the wrong way
round every number falls (DLSS 31.6 and 27.2, FSR 3 30.4 and 23.7), which
checks the signs.

| Check | Result |
|---|---|
| The program itself, Direct3D 12 | DLSS Quality, FSR 3 Performance, DLSS with `preset = high`, widescreen, split screen: pictures correct, HUD sharp |
| Library missing, wrong renderer, card not supported | a message on the screen and in the log, the game goes on without it |
| **Not tested** | FSR 4 (the RTX 3060 cannot run it: AMD's library does not offer it there), any Radeon or Arc card, other RTX cards, whole races at full speed |

## The HUD apart from the 3D

With an upscaler, FSR 1.0 or CAS on, the 2D that the game draws after the 3D
(speedometer, map, position, messages, the pause menu) goes to a picture of
its own and is put over the finished one. Upscaling and sharpening see the
3D only: no halos around the digits, no smear of the last pictures.

The game draws both into the same frame, with the console's blending. The
command list tells where the last projected polygon of the frame is
(`split` in `src/render/rlist.h`). What comes after it goes into a transparent
layer as fine as the window asks for, which keeps for every pixel a colour to
add and the share of the picture that stays: every blending mode of the
console can be written that way. The layer is put over the enlarged picture.
In split screen the 2D of player 1 comes before the 3D of player 2 and has its
part of the same layer.

A frame without 3D (menus, loading, videos) goes through FSR 1.0 and CAS
whole, as before. With all three off nothing changes: the frame is drawn in
one piece.

Compared with the frame drawn in one piece, on the same renderer, and between
the GPU renderers: see the `hud_*` cases of `tests/render_cases.txt`.

## AMD FSR 1.0 and AMD FidelityFX CAS

Both are AMD FidelityFX effects that work on the finished picture: they do not
change what the game draws, need no depth or motion vectors and run on any GPU
vendor. The shaders are AMD's reference code (MIT licence), which stays
**outside the repository**: a build configured with `-DNR_FSR=ON` and/or
`-DNR_CAS=ON` embeds AMD's headers (see [BUILD.md](BUILD.md#amd-fidelityfx-fsr-10-and-cas))
and each GPU renderer compiles them at start, wrapped in its own shader code
(`src/render/ffx.h`, `src/platform/gl_shaders.h`,
`src/platform/win32/d3d_shaders.h`). A build without them keeps the settings,
logs "FSR 1.0 not used" / "CAS not used" and draws as before; the launcher
says so in the row's help.

Order of the passes in a frame, as AMD asks: tone mapping and colour first,
then the upscaling/sharpening, then the screen effects (CRT, scanlines,
grain, vignette); the engine's own overlay (FPS, telemetry) last,
unfiltered. Since 2026-12-23; before, the colour came after FSR and CAS ran
after the screen effects (it sharpened the scanlines and the CRT mask).

| Setting | Passes |
|---|---|
| FSR 1.0 | picture → EASU (tone mapping and colour applied to every texel it reads; enlarges to the window area) → RCAS (sharpening) → present (screen effects only, 1:1) |
| CAS | picture → present (scaling, tone mapping, colour; no effect) → CAS → window; with a screen effect on: → CAS → present (the effect only, 1:1) → window |

Colour space: the picture is 8-bit and sRGB-encoded (perceptual), which is
what EASU and RCAS expect; CAS squares its inputs and takes the square root
of its result (AMD's gamma 2.0 approximation for 8-bit pictures). Tone
mapping itself converts to linear and back (`nr_gfx_grade_pixel`).

Since 2026-12-28 the HUD of a race does not go through FSR and CAS: it is
drawn apart and put over the result ([above](#the-hud-apart-from-the-3d)). It
gets the same tone mapping and colour. The measurements below are from before.

**Noise floor (ours).** Around CAS and RCAS the engine leaves pixels whose
3×3 neighbourhood spans less than about one 15-bit step unsharpened
(smooth ramp from 10/255 to 28/255 of luma range): the console's 4×4
dither and flat gradients. RCAS also runs AMD's noise detection
(`FSR_RCAS_DENOISE`). Without them CAS and RCAS turned the dither of the
asphalt and the sky into a pattern of dots, strongest at internal
resolution 4× where each dithered console pixel is a 4×4 block.

### AMD FSR 1.0

FSR 1.0 is the fifth **Scaling** filter: EASU (edge-adaptive spatial
upsampling) enlarges the picture from the internal resolution (320×240 × N)
to the window, then RCAS sharpens it.

| Item | Value |
|---|---|
| Setting | `video.scaling = fsr1`, `video.fsr1_sharpness = 0.2` (0 sharpest … 2 softest); `--scaling fsr1 --fsr-sharpness S` |
| Renderers | OpenGL 3.3, Direct3D 10/11/12 (and `auto`); not Direct3D 9 (AMD's code needs integer shader operations) nor software |
| Applies | only when the window area is larger than the picture on one axis and smaller on none; otherwise the bilinear filter is used for that frame |
| With an upscaler | left out: the upscaler already makes the picture as large as the window |

Details of this integration:

- AMD's 32-bit path (`FSR_EASU_F`, `FSR_RCAS_F`); the constants
  (`FsrEasuCon`, `FsrRcasCon`) are computed in the shader from the picture
  and window sizes.
- EASU reads groups of 2×2 texels (gather4). Shader Model 4.0 and GLSL 3.30
  have no gather, so the four texels are loaded one by one with the same
  clamp to the edge of the picture; the values are identical.
- The EASU output is kept in an 8-bit target of the window size and read by
  RCAS, whose output is the input of the present pass (mapped 1:1). The
  picture is gamma-encoded, which is what FSR 1.0 expects.
- OpenGL: AMD's GLSL helpers need GLSL 4.20, or GLSL 3.30 with
  `GL_ARB_gpu_shader5` and `GL_ARB_shading_language_packing`; the engine picks
  what the context offers and logs it. Without either, FSR is not used.

### AMD FidelityFX CAS

CAS (Contrast Adaptive Sharpening) sharpens the final picture by an amount
that depends on the local contrast: soft areas get more, strong edges less.

| Item | Value |
|---|---|
| Setting | `video.cas = 1`, `video.cas_sharpness = 0.5` (0 … 1); `--cas S` |
| Where | Effects tab; applied after scaling, tone mapping and colour adjustments and before the screen effect, at the window resolution |
| Renderers | OpenGL, Direct3D 9/10/11/12 (and `auto`); not software |
| With FSR 1.0 | not applied: FSR's RCAS pass already sharpens |

Details of this integration:

- AMD's 32-bit, sharpen-only path (`CasFilter` without scaling). CAS is a
  linear filter; the picture is 8-bit and gamma-encoded, so the inputs are
  squared and the result square-rooted (the gamma 2.0 approximation that AMD
  recommends for this case).
- Direct3D 9 (Shader Model 3) has no integer operations, so `ffx_a.h` is
  replaced there by float-only definitions of the names `ffx_cas.h` uses and
  CAS runs its exact path (`CAS_GO_SLOWER`, no bit-trick approximations). The
  result differs from the other renderers by at most a few levels of 255.
- The Effects tab preview (software) does not show CAS.

### Validation (2026-12-23): A/B captures

Scripted single race (Gold Rush 1), Direct3D 11, window 1280×960, frames
5,050, 5,200, 5,350 and 5,500, internal resolution 1× (picture enlarged 4×)
and 4× (CAS at 1:1; FSR in full screen 1920×1080, 1.125×), console dithering
on. "Overshoot": share of pixels more than 6/255 outside the 2×2 texels of
the 1× picture they come from (4×: outside the 3×3 neighbourhood of the
unsharpened picture); "noise": standard deviation of the detail finer than
a console pixel; "flicker": mean change of that detail between consecutive
frames (5,490–5,497) while driving. Before → after the changes above.

| Setting | HUD digits overshoot | Trees vs sky overshoot | Asphalt noise (bilinear 1.6) | Car decals overshoot | Flicker, trees / far road (bilinear 2.59 / 1.50) |
|---|---|---|---|---|---|
| FSR 1.0, 0.2 stops | 4.84 % → 1.61 % | 2.68 % → 0.53 % | 2.9 → 2.2 | 3.09 % → 0.68 % | 3.92 / 2.36 → 3.54 / 1.99 |
| FSR 1.0, 0.5 stops | 1.64 % → 0.41 % | 0.78 % → 0.17 % | 2.6 → 2.2 | 0.93 % → 0.20 % | |
| FSR 1.0, 0.8 stops | 0.53 % → 0.08 % | 0.21 % → 0.03 % | 2.5 → 2.2 | 0.30 % → 0.03 % | |
| CAS 0.2 | 0.14 % → 0.00 % | 0.03 % → 0.02 % | 1.9 → 1.6 | 0.03 % → 0.00 % | |
| CAS 0.5 | 0.22 % → 0.01 % | 0.06 % → 0.03 % | 2.0 → 1.6 | 0.08 % → 0.01 % | |
| CAS 0.8 | 0.50 % → 0.09 % | 0.28 % → 0.08 % | 2.2 → 1.6 | 0.27 % → 0.05 % | 2.95 / 1.78 → 2.74 / 1.55 |
| CAS 0.5, internal 4× | 12.2 % → 9.1 % | 20.5 % → 12.2 % | 5.3 → 3.6 (bilinear 3.5) | 25.5 % → 15.8 % | |
| CAS 0.8, internal 4× | 19.7 % → 11.5 % | 33.1 % → 15.0 % | 6.1 → 3.6 | 36.4 % → 19.3 % | |

At 4× the remaining overshoot is the sharpening of real edges (the 3×3
reference is the unsharpened picture). Seen zoomed: no halo around the
digits of the speedometer, the map line or the position; the dark rims that
FSR 0.2 drew inside the white digits are mostly gone; the dither of the sky
and asphalt is no longer emphasised; tree and rock edges against the sky
keep a thin sharpened edge with CAS 0.8. EASU still draws the console's
dither more crisply than the bilinear filter (it reconstructs it; noise
2.2 against 1.6): 24-bit colour (no dithering) avoids it. The same frames
on OpenGL, Direct3D 10 and 12 matched Direct3D 11 (identical; OpenGL
within 2/255). With scanlines and ACES tone mapping, CAS no longer
sharpens the scanlines.

Not in the scripted race, so not checked: grandstands, fences, light poles,
bridges and the start line; the tunnel of the stretch was only seen from a
distance (frame 5,500).

### Validation (2026-12-22)

Run in a window on Windows 10 with an NVIDIA GeForce RTX 3060 (driver
621.47), build with `-DNR_FSR=ON -DNR_CAS=ON`, window 960×720:

| Check | Result |
|---|---|
| Shaders compile | OpenGL (the driver offered a 3.3 context: GLSL 3.30 + extensions), Direct3D 9 (CAS), 10, 11, 12; also checked offline with `glslangValidator` (GLSL 4.20 and 3.30 + extensions) and `D3DCompile` (`ps_3_0`, `ps_4_0`, `ps_5_0`) |
| FSR 1.0 vs bilinear, title screen 320×240 → 960×720 | picture aligned (smallest difference with no shift), sharper (mean Laplacian 10.6 against 4.5) |
| CAS 0.8 vs bilinear | sharper (7.7 against 4.5), mean difference below 2 levels of 255 |
| Same frame on every renderer | FSR 1.0: Direct3D 10/11/12 equal to OpenGL within 3/255; CAS: Direct3D 10/11/12 identical to OpenGL, Direct3D 9 within 16/255 (exact path) |
| Combinations | widescreen + PGXP + scanlines + FSR (OpenGL, Direct3D 11); CAS + CRT (Direct3D 12); internal resolution 2 in a 1280×960 window; picture larger than the window (FSR not applied, bilinear used); Direct3D 9 and software with the options on (logged and not used) |
| Race (5,600 frames, scripted, PGXP and widescreen on) | correct with OpenGL + FSR, Direct3D 12 + CAS, Direct3D 11 + FSR at 2×, Direct3D 10 + CAS and Direct3D 9 + CAS (after the Direct3D 9 PGXP fix below) |

## Frame rate (`video.fps`)

| Mode | What it does |
|---|---|
| `original` | console pace (≈59.82 Hz video; the game decides how many frames it draws) |
| `30`, `20` | limits **presentation** to 30/20 frames per second; the game keeps its original pace (sound and gameplay unchanged) |
| `60` | unlocked: turns off the GPU timing model and runs the emulated CPU 3× faster so the game can produce up to 60 frames per second. Combine it with the 60 Hz physics step (`engine.physics_step = 60`) for constant handling |

## Drawing while the game runs

`video.draw_thread` (on). A field of the console that holds a new 3D picture costs
the processor the emulation, the geometry of the scene effects and the calls that
draw it; one after the other, two fields did not fit into the 33.4 ms they
have with everything on. Since 2027-01-02 a thread does the last two parts and shows the
picture, while the next field is emulated (`src/platform/drawer.c`).

- Three command lists go round: one is being recorded, two wait or are drawn.
  With two the emulation would wait for the field with 3D, and nothing is won.
- The geometry is read from the game's memory, so RAM and video memory are copied with
  each 3D picture (3 MB, a third of a millisecond).
- The emulation does not see any of it: the same inputs give the same race.
- Measured with the user's settings (Vulkan, DLSS, everything on, 1707×960) on a
  Ryzen 7 5700X with four of its sixteen threads and an RTX 3060, in short runs that keep the
  card under a quarter of its time:

  | Race | One after the other | With the thread |
  |---|---:|---:|
  | Bad Lands 1 | 85% of the console's speed | 119% |
  | Bad Lands 2 | 86% | 131% |
  | Bad Lands 3 | 95% | 133% |

  Above 100% is room to spare: the game never runs faster than the console.
- The picture is the same, pixel for pixel (Vulkan, Direct3D 12 and 11), and the lists
  handed to the renderer byte for byte, without the baked light, which comes from
  a thread of its own.
- One after the other, as before: OpenGL and Direct3D 9 (their calls are bound to one
  thread), the software renderer, texture packs and models of mods, dynamic
  resolution and the limit of the graphics card (they measure field by field), films,
  and the picture after a pause, a change of size or a lost device.

## Limit of the graphics card

`engine.gpu_limit` (launcher: General > **Graphics card limit**) = 75, 50 or 25
percent, for less heat and noise; `engine.cpu_limit` does the same with the
processor, by running the game on that part of its logical processors only.

**What is measured** (`src/platform/gpuload.c`, ten times a second): the time
the card worked for the game, from the counters behind the Task Manager, each
stretch counted at the clock the card had. A card with little to do slows its
clock down and is then busy most of the time with very little work: an RTX 3060
at 210 of its 2,130 MHz took 15 to 18 of its 170 W while it was "busy" from 30
to over 100% of the time (engines added up). Counted by time alone, a limit of
25% would leave a race at the console's resolution with a few pictures a
second, for a card that is cold already. So 25% means a quarter of the work the
card can do, and **the Task Manager may show more**. The FPS counter shows the
figure the limit goes by. Without the clock (drivers from before 2018, Linux)
the time counts as it is, which is stricter; on Linux it comes from the
kernel's drivers, or from OpenGL's own timers with NVIDIA's.

**What it does** (`src/render/gpulimit.c`), in this order, over any second:

1. only pictures that differ from the one on the screen are shown;
2. the supersampling and then the internal resolution go down, as far as the
   measurement says is needed;
3. fewer of the new pictures are shown.

It takes one to three seconds to act when a heavy scene begins, does not judge
the first second and a half of a renderer, and gives everything back when there
has been room for five seconds (longer each time that proves too early). The
game keeps its own pace throughout. Other programs that use the card at the
same time make the game's own share look larger.

Checked on 2026-12-28: against a simulated card at the three limits
(`nr_scene_tests`), and with Direct3D 12 and OpenGL on the RTX 3060 in slow
motion (the game five times slower, the load scaled up for the limiter), so
that the card stayed below a quarter of its time.

## Intro and FMV playback speed

Version 0.3.0 fixes the slow intro video reported for 0.2.0 (audio and picture
were in sync but both ran slowly). The cause: the native MDEC decoder was
charged as one indivisible block of CPU time (about 600 000 cycles), so CD-ROM
and timer interrupts that fell inside it were serviced late; the game's
streaming loop then lost sectors and waited for the next disc revolution. The
native routine's time is now consumed cycle by cycle, with interrupts serviced
in the middle as on the console. The intro now plays at the disc's 15 frames
per second. The approach is the same idea the REDRIVER2 project uses for its
FMV player (pace by the stream's own frame time, never by the decoding cost).

## In-game keys

| Key | Function |
|---|---|
| Esc | pauses the game and asks "Do you want to close the Engine?" (Yes/No), then whether to save its state ([CONFIG.md](CONFIG.md#save-states)) |
| F10 | telemetry: speed, lap and race position of each player, read from the game ([RAM_MAP.md](RAM_MAP.md)) |
| F11 | toggle full screen |
| F12 | save a PNG screenshot (in the user data folder) |
