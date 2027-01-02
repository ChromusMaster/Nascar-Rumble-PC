# Changelog

All notable changes to NR Engine. Dates are YYYY-MM-DD. The numbering
restarted at 0.0.4-alpha01 (builds 0.1.0 to 0.3.3 were internal); the Debian
package uses the epoch `1:` so that `1:0.0.6~alpha` replaces 0.3.x, 0.0.4 and
0.0.5.

Tags: `0.0.5-alpha` is the merge of `claude-features-v7` into `main` (61fc9d8,
2026-12-31) and holds every section marked 0.0.5-alpha below; it is a mark in the
history, not a release. `0.0.4-alpha01` is the commit that sets that version (f9d0ad8).
`0.0.4-alpha` points to ce3e705 (the 0.3.3 merge) and `0.0.3-alpha` to
853f853 (a commit of the `fix/0.3.2-memcard-seam` branch that is not in
`main`); both are kept so that existing links and releases keep working.

## Unreleased (0.0.6-alpha; branch `claude-features-v9`)

- **Save states**, like those of an emulator ([CONFIG.md](docs/CONFIG.md#save-states)).
  After Esc and Yes the engine asks whether to save the state of the game: eight
  slots with picture and date; save and close, save and keep playing, close
  without saving, or back to the game. Closing the window saves the state by itself
  when none was saved since the start, and the next start asks whether to open the
  last one. A save state holds no memory card and does not replace it.
- The dialogs of the engine's window speak the language of the launcher (all 17),
  with its fonts, and take the mouse too. Before, the question after Esc was in English
  only.
- **Every texture of the game listed** in [docs/TEXTURES.md](docs/TEXTURES.md): page, region,
  place in video memory, what it shows, and its name for asset packs; found with Ghidra
  and compared with a race. No picture and no code is in it.
- Fixed: `nrtool cpag`, and the materials of the 3D audio, read the corners of a
  texture region the wrong way round, so many regions came out in the colours of
  another one.
- Fixed: `nrtool export-text` left out the messages that follow a table of pointers
  (a vehicle's name and a warning on the road), and a translation could not replace them.
- Fixed: a snapshot taken with another translation, or with an older version of the
  same one, could show cut or empty menu texts until the next menu.
- Translations of the whole game cannot be in the repository: checked against the
  law of Brazil and of the United States ([LEGAL.md](docs/LEGAL.md#translations-of-the-game)).
  `check_package.py` refuses them.
- Snapshots no longer hold the contents and the file names of the memory cards.
- **Faster with the scene effects on**: the picture is drawn on a thread of its own while
  the next one is emulated (`video.draw_thread`, [GRAPHICS.md](docs/GRAPHICS.md#drawing-while-the-game-runs)).
  Vulkan and Direct3D 10/11/12.
- Fixed: cars farther away than about 41 m had no wheels with the improved models.
- Fixed: in widescreen the rear-view mirror took a third more of the width than it
  should and stood out of its frame.
- Fixed: patches of shadow came and went on the improved terrain between 40 and 90 m
  from the camera, with shadow maps and with rays.
- Fixed: a renderer whose scene effects were turned off and on again with the same settings
  stayed without them (seen by `nr_render_check`; the window does not do that).

## 0.0.6-alpha, before that (branch `claude-features-v8`, merged into `main` on 2027-01-01)

- Version 0.0.6-alpha (Debian `1:0.0.6~alpha`).
- **Sharper picture**, after a comparison with DuckStation at the same moments of the same
  races ([what was found](docs/GRAPHICS.md#compared-with-duckstation)); all of
  it is this engine's own code:
  - texture filter **`edges`** (launcher: Smooth outlines): clean curves instead of stairs in
    lettering, logos, lines and outlines, while photographs stay as soft as with
    the bilinear filter ([how](docs/GRAPHICS.md#texture-filters)). Every
    renderer but Direct3D 9, which draws it as bilinear;
  - the 2D has a filter of its own, `video.sprite_filter`: letters, HUD and menus
    no longer depend on that of the 3D. `video.texture_filter` takes names now;
    the old numbers still work;
  - `video.film_smoothing`: the films without the grid of their blocks and the
    stairs along coloured edges;
  - `video.scaling = lanczos`: sharper than bilinear, without halos, and clean
    when the picture is larger than the window;
  - the television effect (`crt`) was written again: lines that grow with the light,
    stripes of phosphor, and no loss of brightness;
  - scene effects: dark paint no longer reflects the sky as if it were glass (a
    blue patch on the bumper), and paint reflects a little less.
- `scripts/picture_compare.py` takes the same pictures of the game from this
  engine and from DuckStation ([TESTS.md](docs/TESTS.md#the-same-pictures-from-another-emulator-picture_comparepy)).
- **DualShock.** The game finds a controller with two sticks and two motors when
  the player's has them: the left stick steers as far as it is pushed, and the
  controller shakes as the game wants it. New settings `pad1.type` and
  `pad2.type` (`auto`, `dualshock`, `digital`; launcher: Controls), options
  `--pad1-type` and `--pad2-type`, `stick=X,Y` in input scripts. The launcher
  shows where the sticks are and has a button that tests the motors
  ([CONTROLLERS.md](docs/CONTROLLERS.md#dualshock-or-digital)). Before, the
  engine only offered a digital controller, and its documents said wrongly that the
  game reads nothing else.
- **Compared with another emulator, step by step.** `scripts/ref_compare.py`
  runs the same race here and in DuckStation with the console's own BIOS and compares
  every byte that decides how it goes on: 1,400 steps of a race with six cars,
  Time Trial, split screen, a DualShock, 300 steps on each of the 21 tracks, a
  whole championship with its points and unlocks, and the music. All the same
  ([TESTS.md](docs/TESTS.md#against-another-emulator-ref_comparepy)).
- Fixed, found by that comparison: the engine's own kernel destroyed five
  instructions of the game while it started (`80080028`, in the code of the Controller
  screen). The game patches the console's kernel for its memory card; two
  words it reads there to find the place led into the game itself.
- Fixed: the rear-view mirror (R1) with DLSS or FSR made the upscaler start again
  twice per picture, and TAA and the exposure begin anew: up to four times the time
  for a picture that flickered. The mirror has a memory of its own now
  ([GRAPHICS.md](docs/GRAPHICS.md#validation-2026-12-28-1)).
- Fixed: after the music of a race the drive reads on into the files of other
  tracks, and the engine took the last one for the track of the race: baked
  light, ray tracing and the 3D sound could use the wrong one. It goes by the
  name of the file the game keeps now.
- **Linux, run at last** (Debian 13 and Ubuntu 26.04 in containers): unit tests,
  the whole suite with the disc, OpenGL against Vulkan, the package
  installed on a clean system, started and removed
  ([TESTS.md](docs/TESTS.md#linux)). Two faults fixed there: ray tracing by Vulkan's ray
  queries saw nothing with Mesa's driver for computers without a graphics card;
  and where the X server offers SDL no picture format for OpenGL over GLX, the
  window is opened over EGL.
- The nine hidden vehicles were picked up, one by one, on the running game, and found
  again on the memory card ([TRACKS.md](docs/TRACKS.md#the-nine-hidden-vehicles)).
- `nrtests` has three runs more: the hidden vehicles, every button of a race with
  the sticks and the motors, and a race of two players driven whole on a split
  screen. New unit tests: the protocol of both controllers, the mirror, the
  track of the race; `nr_sdl_tests` goes through every button, the sticks and the
  motors of a virtual controller.

## 0.0.5-alpha (branch `claude-features-v7`, merged into `main` on 2026-12-31)

- The lost truck (`game.lost_truck`) has the name of its driver, **Jay
  Sauter**, instead of the placeholder "Lost Truck". The game gives no name for
  it: the driver was identified by the number, the sponsor on the paint and the
  season ([VEHICLES.md](docs/VEHICLES.md#model-35-the-lost-truck-number-3-e)).
  Why it may have been hidden is [written there too](docs/VEHICLES.md#why-it-may-be-hidden-h):
  what is known, and hypotheses marked as such.
- Every mode of the game was played to its end by a program with the
  controller: the 21 tracks, the six cups of Rookie, Pro and Elite from an empty
  profile, Legends, Wild Card and EA Cup, teams, two players, Time Trial,
  Showdown, Showcase. [STATUS.md](docs/STATUS.md#game-modes) and the README have
  the table, with what stays open. No fault of the engine showed up.
- `nrtests` with the disc has five runs more, that end races: a race of four
  laps driven whole, the championships of Rookie with the memory card and the
  console switched on again, the ends of Pro and Elite, the other modes, and
  two players. Results, points, trophies, records and everything that opens are
  checked, and compared with reference values, also with the native routines on
  ([TESTS.md](docs/TESTS.md#with-the-users-data-nr_disc)). The suite takes about
  13 minutes now (9 before).
- Documents: what opens what is confirmed on the running game; the Fast Track
  also counts with two players; the questions before saving have No chosen
  ([TROPHIES.md](docs/TROPHIES.md), [SAVES.md](docs/SAVES.md)).

## 0.0.5-alpha (branch `claude-features-v6`, merged into `main` on 2026-12-31)

- Three findings of GitHub's code scanning (CodeQL):
  - the launcher gave texts that may come from a translation file
    (`mods/Language/<code>/launcher.ini`) to `snprintf` as its format. The file
    was checked when read, so that only `%s` and `%d` in the places of the
    original got through; now such a text is never a format, there and in five
    more places that were not reported (`l10n_fill`);
  - Vulkan: the descriptions of what the shaders read are filled in full, so
    nothing has to be cleared first.
- Quality of life of the new engine, off by default (launcher: Advanced):
  - `game.lost_truck`: the disc holds a complete truck, number 3, that the
    original never shows. It takes the place of one of the six trucks, in the
    menus and in races;
  - `game.lost_lines`: six lines of the narrator, for being hit again by the
    same car, that a mistake in the original's code keeps silent.
- Fixed: lap and place in the telemetry (F10, `--telemetry`), in the race test
  and in the cheats `p1_lap` and `p2_lap` were another racer's in some races:
  the engine read fixed addresses, and the records move with the grid. They
  follow the player now, with two players too.
- Fixed: `nrtool cars` listed 32 of the 56 vehicles, from the 24th on.
- Documentation of how the game works inside, from a survey of the executable
  with Ghidra (2026-12-31), checked with the engine's RAM, two real saves and
  saves made for the test:
  - [VEHICLES.md](docs/VEHICLES.md): all 56 vehicles (the earlier documents
    had 32, starting at the wrong record), their resources, the 13 kinds of
    handling, the racers of a race, and a truck on the disc that nobody
    drives;
  - [TRACKS.md](docs/TRACKS.md): the 21 tracks, the kinds of race, the script
    language of the tracks and the nine hidden vehicles;
  - [SPEECH.md](docs/SPEECH.md): the narrator's 55 events, when each may be
    said, and the 498 clips by name, number and length;
  - [TROPHIES.md](docs/TROPHIES.md): the eight cups, the trophies, and what
    opens each class, locale, track and vehicle;
  - [SAVES.md](docs/SAVES.md): the memory card file byte by byte and the
    password bit by bit;
  - [TEXTS.md](docs/TEXTS.md): the 285 menu texts by number, the 20 screens,
    and the messages of the executable by address;
  - [RAM_MAP.md](docs/RAM_MAP.md): laps, places, times and prizes of all
    racers. Correction: `801A2E00`, `801A41F6` and `801A4214` belong to a place
    on the grid, not to player 1;
  - [FORMATS.md](docs/FORMATS.md): purpose of the resource types; speech plays
    at 11,025 Hz.

## 0.0.5-alpha (branch `claude-features-v5`, merged into `main` on 2026-12-30)

- Fixed, from the user's six recordings of replays (2026-12-29), all of them
  with the scene effects on ([GRAPHICS.md](docs/GRAPHICS.md#the-3d-built-again)):
  - at every cut of the camera one or two pictures without effects, dark and
    with coarse textures, one of them in a corner of the window, and the
    colours of the shot before for a second;
  - the results panel flickered between the picture with and without effects,
    and the first pictures of a race could be at 4:3;
  - prizes: explosions, flames and the shock wave missing or cut; the shield
    opaque, coming up to a second late and staying as long; the
    protection of the tyres smeared into flames;
  - houses, forest and other parts of the backdrop in front of the road, or
    missing, in single pictures;
  - the whole picture brighter and darker from one picture to the next while
    driving towards the light, above all in the city at night;
  - ground and rock that jumped as detail was added, textures that changed
    size back and forth, light that came on in steps, a road trembling under
    the cars;
  - the inside of a car filling the picture when a replay drives it through
    the camera.
- Tornado, storm and other prizes with smoke and fire, with the scene effects
  on ([GRAPHICS.md](docs/GRAPHICS.md#the-3d-built-again)):
  - they are where they are: no longer seen through walls, bridges and hills,
    nor missing before them. On the console, and here before, a part of the
    tornado stayed in sight behind the scenery;
  - the body of the tornado covers half of what is behind it. On the console
    it only adds light, or takes some by day, and one saw through it between
    its two solid clouds. A deliberate difference;
  - lamp posts and houses no longer show as outlines through black smoke, and
    fire and smoke no longer change places from picture to picture;
  - the sparks and the shine of the shield, which were missing, and its
    colours at night.
- Fixed, with PGXP: the glow of a lamp lost corners, which were drawn towards
  the middle of the screen; bolts of lightning had a second half beside them;
  black cracks in the sky, and corners of smoke at the distance of a wall, in
  single pictures ([GRAPHICS.md](docs/GRAPHICS.md#pgxp)).
- Fixed: Vulkan left passes out (a black picture) when many effects were on.
- One build folder, `build/`: every script uses it, and starts it again when
  the configuration is not the one of the last time (`scripts/build_folder.sh`).
  Before, each script and compiler had a folder of its own
  ([BUILD.md](docs/BUILD.md#32-build-with-the-helper-script)).

## 0.0.5-alpha (branch `claude-features-v4`, merged into `main` on 2026-12-28)

- Fixed: 3D sound in split screen. The game plays every sound of a two-player
  race once for each player; both were placed around player 1's camera. Now
  each one is placed around its own player's, player 1 in the left half of the
  room and player 2 in the right one, as on the console
  ([AUDIO.md](docs/AUDIO.md#split-screen)). Own engine and Steam Audio.
- Fixed: on the car, cup and track selection in widescreen, the logo, the
  arrow and the thumbnails jumped to the side for a moment every 1.5 seconds.
  These screens are shown at 4:3 now, like the other menus
  ([GRAPHICS.md](docs/GRAPHICS.md#widescreen)).
- Fixed: with PGXP, counters and 2D corners that looked like a projected
  vertex were taken for one. It bent some 2D pictures and distant scenery and,
  in split screen, drew the second player's map and gauge in the wrong place.
- Vulkan renderer (`video.renderer = vulkan`), for Windows and Linux, with what
  only Direct3D 12 had: rays traced by the card and the upscalers, besides every
  scene effect, MSAA, FSR 1.0, CAS and the HUD apart. The build needs Khronos'
  headers; whoever plays needs only the graphics driver. Tested on Windows with
  a GeForce RTX 3060; **not run on Linux yet**
  ([GRAPHICS.md](docs/GRAPHICS.md#vulkan)).
- NVIDIA DLSS and AMD FSR 2, 3 and 4 on Direct3D 12 and Vulkan (launcher,
  Graphics tab). The library is the vendor's and not included: the player puts
  `nvngx_dlss.dll`, `amd_fidelityfx_upscaler_dx12.dll` or
  `amd_fidelityfx_upscaler_vk.dll` next to the program
  ([CONFIG.md](docs/CONFIG.md#dlss-and-fsr-the-file-you-supply)). DLSS
  310.9.16, FSR 2.3.4 and FSR 3.1.6 tested on a GeForce RTX 3060; FSR 4 is
  built but was never run, and frame generation is not implemented
  ([GRAPHICS.md](docs/GRAPHICS.md#temporal-upscalers-dlss-fsr-2-fsr-3-fsr-4)).
- With an upscaler, FSR 1.0 or CAS, the HUD of a race is drawn apart and put
  over the result, on every GPU renderer: no more halos around its digits
  ([GRAPHICS.md](docs/GRAPHICS.md#the-hud-apart-from-the-3d)).
- `engine.physics_parts = fine` (launcher: Advanced, "Collision checks"; off by
  default): the cars move and are tested against walls, ground and each other
  in parts of 1/60 s, at any frame rate
  ([NATIVE.md](docs/NATIVE.md#the-cars-2026-12-28)).
- With `--native-trials` all the code of the cars and their collisions runs
  without the interpreter (53,975 instructions covered, 18,753 before), with
  the same pictures.
- Documented: how the game moves the cars, and the limit of height that some
  places of the track put on a jumping car ([STATUS.md](docs/STATUS.md)).
- `video.dlss_model` is now `default`, `k`, `l` or `m`, the networks that DLSS
  offers (before: `cnn`, `transformer`, which nothing used).
- Limits for less heat (launcher, General tab): the most of the processor and
  of the graphics card the game may use, 25, 50, 75% or no limit (the default).
  The card's limit goes by the work it does at the clock it has, not by the
  time it is busy ([GRAPHICS.md](docs/GRAPHICS.md#limit-of-the-graphics-card)).
- The launcher explains every option and each of its choices in a box next to
  the pointer, and the items of an open list; English and Brazilian Portuguese.
- Tests: `nr_step_check` no longer depends on luck for loads with an odd
  offset, and cannot hang on a random address of a device register.
- `scripts/limit.py` finds the program through `PATH` (Windows took WSL's
  `bash` instead of Git's).

## 0.0.5-alpha (branch `claude-features-v3`, merged into `main` on 2026-12-28)

- Scene effects on the five GPU renderers (`[scene]` in `nrengine.ini`,
  `--scene KEY=VALUE`, the launcher's Scene tab; all off by default): SSAO and
  SSGI, cascaded sun shadows (hard, soft, PCSS), contact shadows, light baked
  with ray tracing, GGX highlights with clear coat, screen-space reflections,
  fog, light shafts, god rays, clouds, rain and snow with synthesised sound,
  `.hdr` sky, TAA, TSR, SMAA, motion blur, depth of field, bloom, lens flare
  and dirt, chromatic aberration, vignette, grain, heat haze, camera shake,
  automatic exposure and `.cube` colour tables. The HUD is drawn over them.
- The 3D built again from the game's own data in RAM, while it runs: a depth
  buffer, curved cars and track, relief on rock and soil, the stretches the
  game leaves out, grass, tyre marks and a worn road. The physics is the
  game's; the cars are drawn at the height of the new ground.
- Reflections of what is not on screen: a probe around the car, or rays.
  Ray-traced reflections, sun shadows and ambient light on any card with
  OpenGL or Direct3D 10 to 12, with options in the launcher.
- DXR on Direct3D 12 (`scene.rt_dxr`, on by default): the ray tracing units of
  the card trace those rays, for the same picture at 2.0 to 2.5 times less
  work. Cards without them keep using the shaders.
- Models of the user's own in asset packs (`models/<id>.obj`), and a dump of
  the game's as a starting point.
- The layout of the models and of the track in memory is documented
  (docs/FORMATS.md).
- Fixed: the cars were only found on Copper Canyon (their records lie elsewhere
  on other tracks), so the 3D sound and the motion of the cars in the scene
  effects were wrong on the other tracks.
- Direct3D keeps its compiled shaders (`shaders/` in the settings folder): only
  the first start with a set of effects compiles them.
- Tests: the checks with the game's data run side by side (500 s instead of
  about 16 minutes), and `nr_render_check` compares the renderers without a
  window (63 pictures in 144 s), both within a quarter of the computer;
  `scripts/limit.py` keeps any other command to it.
- Validation (2026-12-28): CTest 12/12 (GCC) and 11/11 (MSVC, also with
  AddressSanitizer); 3,139 ok with the disc, golden values unchanged; 15
  scenes compared on the five GPU renderers without a failure.
- Fixed: the package check refused the launcher pictures of 2026-12-27; they
  were reviewed and their SHA-256 recorded.
- Direct3D 12 prepares a picture while the graphics card still draws the last
  one (it waited for every one before): with `ultra` and rays the race went
  from 0.77 of the console's pace to all of it.
- Anisotropic filtering (2x to 16x) on the GPU renderers.
- Dynamic resolution (`scene.dynamic_resolution`), only when the drawing is
  what makes the frames late.
- Semi-transparent primitives are batched and primitives outside the drawing
  area skipped: 674 to 390 draw calls per frame in a race, same pixels.
- Unused code is left out of the programs (`NR_DROP_UNUSED`).

## 0.0.5-alpha (branch `claude-features`, merged into `main` on 2026-12-22)

- AMD FSR 1.0 and AMD FidelityFX CAS work on the GPU renderers in builds
  made with AMD's reference code (`-DNR_FSR=ON -DNR_FSR_SDK_DIR=<folder>`,
  `-DNR_CAS=ON -DNR_CAS_SDK_DIR=<folder>`). The code stays outside the
  repository; CMake embeds its headers in a generated file of the build
  folder and the renderers compile them at start (`src/render/ffx.c`,
  `docs/BUILD.md`):
  - FSR 1.0 (`video.scaling = fsr1`): EASU enlarges to the window area,
    RCAS sharpens (`video.fsr1_sharpness`), then the present pass applies
    effects and colour without further scaling; OpenGL and Direct3D
    10/11/12; the bilinear filter when the window is not larger than the
    picture;
  - CAS (`video.cas`, `video.cas_sharpness`): after the present pass, at the
    window resolution, with AMD's gamma 2.0 approximation for 8-bit input;
    OpenGL and Direct3D 9/10/11/12 (Direct3D 9 through a float-only
    replacement of `ffx_a.h` and CAS's exact path);
  - the passes are built only when the option is on; a shader that does not
    compile is logged and the frame is drawn as before; builds without the
    AMD code log the option and ignore it, and the launcher says so;
  - OpenGL uses GLSL 4.20 when the context offers it, otherwise GLSL 3.30
    with `GL_ARB_gpu_shader5` and `GL_ARB_shading_language_packing`;
  - `THIRD_PARTY_NOTICES.md` carries AMD's MIT licence and `cmake --install`
    installs AMD's licence files; `nrengine.ini.example` lists the options.
- Validation (2026-12-22): GCC 16.2 and MSVC, with and without the AMD code,
  warnings as errors; CTest 7/7 (GCC) and 6/6 (MSVC); `nrtests` 984 ok and
  3,123 ok with the disc, golden values unchanged; new `test_ffx` group.
  Every renderer compiled the passes and ran in a window on an NVIDIA RTX
  3060: Direct3D 10/11/12 match OpenGL (FSR within 3/255, CAS identical).
- Direct3D 9 with PGXP drew the 3D textures corrupted (found by the same
  window runs: scripted race with PGXP and widescreen). Shader Model 3 has
  no `nointerpolation`, so the per-primitive attributes (texture page,
  palette, mode and flags, UV clamp, texture window) were interpolated with
  perspective once PGXP gave the vertices different `w`, and the rounding
  broke the bit extraction. The primitive shader now rounds them back to
  whole numbers: Direct3D 9 matches Direct3D 10 (mean difference 0.08/255,
  from CAS's exact path) and is unchanged without PGXP. OpenGL and Direct3D
  10/11/12 were already correct. Menus and loading screens on the GPU
  renderers remain to check ([STATUS.md](docs/STATUS.md) item 01).
- `scripts/gen_d3d10.py` reproduces `vb_d3d10.c` exactly again (one
  replacement had gone stale).
- CHD disc images (MAME format, version 5) are read with the engine's own
  code (`src/disc/chd.c`, `chd_lzma.c`, `chd_flac.c`, `src/common/inflate.c`):
  `cdlz`, `cdzl`, `cdfl`, `lzma`, `zlib`, uncompressed and self-referencing
  hunks, CRC-16 of every hunk, ECC rebuilt for data sectors, CD audio served
  little-endian; `.chd` in the disc search, the launcher and the file picker.
  The user's disc converted with `chdman` gives the same 111,075 raw sectors
  as the `.bin`; the game tests from the CHD reproduce the reference values.
  New test program `nr_chd_tests` with a synthetic CHD (`tests/data`).
- New test program `nr_asset_tests` (synthetic data only): PNG, WAV,
  SPU-ADPCM encoding, `.AV` stream re-encoding, texture identification and
  replacement, cheat names.
- Asset packs in mods: textures (`textures/<index>_<clut>.png`, identified by
  the uploaded picture and palette, higher resolutions drawn from an atlas on
  every renderer), sound effects (`sounds/<hash>.wav`, by SPU sample) and the
  streams of `.AV` files (`audio/<FILE.AV>/<stream>.wav`, re-encoded into
  SPU-ADPCM; music at 14,262 Hz, measured); `--dump-assets` /
  `mods.dump_assets` writes what the game uses, named for a pack. Checked in
  a scripted race: texture replacement on the software and GPU renderers,
  replaced sounds, music tones at 439.75 / 659.75 Hz for 440 / 660 Hz.
- Cheats in mods (`cheats.txt`): GameShark-style 80/30/D0/D1/E0/E1 codes and
  named values of the RAM map, applied every frame and logged as a modded
  run. The launcher's Advanced tab switches the mods it finds (`mods.load`).
- RAM map checked on this engine (`docs/RAM_MAP.md`, `src/app/gamestate.c`):
  player car pointer, speed, lap counters, roster; telemetry with F10 and
  `--telemetry N`; the race test checks speed and lap.
- Formats: `Cpag` texture pages (including the 8-bit `PDAT` variant), the
  `Ctrk` centre line (unsigned coordinates) and the car roster, with
  `nrtool cpag`, `ctrk` and `cars`; PNG reading and RGBA PNG writing.
- Acknowledgements: RecompOne and nascar-rumble-modsdk for ideas and notes
  (no code copied), MAME for the CHD format.
- 3D sound and ray-traced acoustics (`docs/AUDIO.md`, launcher Audio tab,
  `[audio]` settings): the SPU delivers the voices the game places in the
  world apart from the rest (output path only, the emulation is unchanged);
  they are placed around the camera with panning (stereo, 5.1, 7.1) or a
  head model on headphones (Woodworth ITD, Brown-Duda head shadow); rays on
  the track mesh give occlusion, early reflections and a reverb that
  follows the surroundings; output at 44.1/48/96 kHz with a windowed-sinc
  resampler that also follows the device clock; cubic interpolation and the
  console reverb level as options. Valve's Steam Audio (Apache-2.0) is an
  optional second engine (`-DNR_STEAMAUDIO=ON`, SDK outside the repository,
  library loaded at run time). New test program `nr_audio3d_tests`.
- RAM map: the pool of race objects (all six cars: id, type, racer index,
  orientation, position), the cameras of both players (position and the
  orientation of the game's view record), the game's sound records (voice to
  emitter to object); world scale about 675 units per metre
  (`docs/RAM_MAP.md`, `src/app/gamestate.c`). Correction: the lap block at
  `801A2E00` is per human player, not per car.
- Track mesh: the `TSEG` chunks of `Ctrk` decoded (packed vertices, faces);
  checked against the vertices the game transforms; all 21 race tracks
  decode (`nrtool ctrk-obj` exports OBJ).
- Audio cost measured and reduced (`docs/AUDIO.md`): rays counted and timed
  (0.69 µs per ray in Release), whole processing 1.13 % of one core; the
  head-shadow filter without divisions, silent voices skipped, a plain copy
  when no rate conversion is needed (-20 % in Debug). Release builds with
  `-O3` and warnings as errors build again (three new warnings fixed).
- The audio processing runs on a thread of its own (`audio.thread`,
  default on; `nr_worker` in `src/common/thread.c`): the emulation thread
  only hands each frame's samples and scene over. The scripted race takes
  21.7–22.2 s instead of 24.2 s (Release), no longer than with the console's
  audio; the own engine's output is identical byte for byte.
- Anti-aliasing: MSAA 2x/4x/8x on every GPU renderer (multisampled VRAM
  target, resolved region by region into the read copy whenever the replay
  reads it) and FXAA on every renderer (own implementation of Lottes'
  method, at the internal resolution, first in the chain). The launcher
  shows both on the Graphics tab. SMAA, MLAA, CMAA, TAA, TSSAA, TXAA, CSAA,
  EQAA and DEAA were looked at and left out, with the reasons in
  docs/GRAPHICS.md.
- AMD FSR 1.0 and CAS: the passes follow AMD's order (tone mapping and
  colour before them, CRT/scanlines/grain/vignette after them; CAS used to
  sharpen the scanlines); RCAS runs AMD's noise detection and both leave
  the console's dither unsharpened (a noise floor of about one 15-bit
  step). Measured on race captures: overshoot around HUD digits with FSR
  0.2 from 4.8 % to 1.6 % of pixels, dither noise of the asphalt with CAS
  back to the bilinear level, less flicker in motion (docs/GRAPHICS.md).
- `--verify-natives` no longer stalls with the native trials (seen from a
  snapshot of the race: the CD-ROM read past the end of the disc and the
  game stopped). The native now runs first; the machine (RAM, scratchpad,
  CPU, devices, kernel state, clock) goes back and the original runs to the
  point where the native stopped, so routines that start or resume inside a
  function are verified too; a cycle budget lets the original run as usual
  when it does not get there; routines that wait on interrupts or devices
  are not verified. 600 frames of the race from that snapshot: 896,337
  checks, 0 mismatches (`docs/NATIVE.md`).
- The SPU reverb runs between the 39-tap FIR filters of the console
  (deviation D5 removed). The game uses its reverb outside the race (in the
  one-lap session from 111.9 s to 148.4 s).
- 3D audio: every triangle of the track mesh has a material (hard, soil,
  vegetation, water) taken from the colour of its texture region (`TTEX`,
  now decoded); echoes keep what the surface does not absorb and the reverb
  time follows the surfaces around (own engine and Steam Audio). 8-bit
  texture pages with a 4-bit smallest level decode now (one page of each
  Gold Rush track failed). `TCOL` is a colour table, not collision.
- RAM map: race position of player 1 in a single-player race
  (`801A41F6`).
- The GPU renderers honour the mask bit (GP0 `E6h`): set and check, in
  primitives and VRAM copies. `NR_TEST_MASK=1` turns it on for everything
  drawn; at 1× OpenGL and Direct3D 9/10/11/12 gave the same pixels as the
  software renderer at 7 frames, with and without it.
- Widescreen fixes from the user's test video (Direct3D 12, race results):
  the results panel no longer switches between 16:9 and 4:3 every other
  vblank (a vblank without 3D is a 2D screen only when its 2D covers 90 % of
  the screen, measured once per pixel area, or half of it after a second
  without 3D); widescreen always shows 16:9, opens a 16:9 window, and the
  launcher turns it off when 4:3 or Stretch is chosen. Debug log lines for
  each 3D/2D switch and for the camera lens of the widened view test.
- The launcher offers only what the build can run: MSAA, anisotropic
  filtering and the temporal upscalers (no renderer code yet) are hidden and
  kept off; AMD FSR 1.0 / CAS and the Steam Audio engine appear only when the
  build has them (`NRLAUNCHER_SHOW_PREPARED=1` shows everything).
- Diagnostics: `--gte-log` (every perspective transform of a frame),
  `--voice-log` (sounding SPU voices), `--ram-at` also writes the
  scratchpad; `--watch-pc` prints more registers.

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
