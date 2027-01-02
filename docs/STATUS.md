# Implementation status

This document records what is implemented, what was validated and how, the
known differences from the original hardware/game and what is missing.
**Full compatibility with the original game is not claimed.**

Current version: **0.0.6-alpha** (alpha, in development, branch
`claude-features-v9`). Versions 0.1.0 to 0.3.2 were internal development builds;
the numbering restarted at 0.0.4-alpha01 to make the project's stage clear.
**0.0.5-alpha** (tag on `main`, 2026-12-31, not released as packages) goes from
the exact event dispatch and the native race work of 2026-12-21 to every game
mode played to its end; what each branch brought is in
[CHANGELOG.md](../CHANGELOG.md). The Debian
package uses the epoch `1:` so that `1:0.0.6~alpha` replaces an installed
0.3.x, 0.0.4 or 0.0.5 package.

Reference used for all validation: NASCAR Rumble (USA), SLUS-01068, CUE/BIN
image of 111 075 sectors, executable SHA-1
`2726ac3e6f3d756f78982f7c66e507fc3aaf7aff`.

## Game modes

Every mode of the game, and how far each one was taken on this engine
(2026-12-31, branch `claude-features-v7`). The words mean exactly this:

- **driven**: whole races with throttle, brake and steering alone, by a small
  program that steers along the middle of the road (`tests/play.c`); nothing in
  the game's memory is touched.
- **to the end**: started from the menus; once the race runs, the racers are put
  at the last metres of their last lap, one after the other, and the clock is
  moved. From the finishing line on everything is the game's: places, times,
  results, points, records, what is unlocked, the way back to the menu.
- **every run**: `nrtests` does it again each time it runs with the disc
  ([TESTS.md](TESTS.md#with-the-users-data-nr_disc)).

All of it ran without a window on Windows 10, and what `nrtests` repeats on
Debian 13 and Ubuntu 26.04 as well. A person driving whole races in a
window, on the GPU renderers, is another test, and it is still open.

**Against a reference** (2027-01-01): `scripts/ref_compare.py` runs the same race on this
engine and on DuckStation with the console's BIOS, and compares after every step
all that decides how the race goes on
([TESTS.md](TESTS.md#against-another-emulator-ref_comparepy)). Single Race,
Time Trial, split screen, a DualShock, **each of the 21 tracks** (300 steps) and the whole Gold
Rush championship with its points and unlocks were the same, byte for byte.

| Mode | Classes and cups played to the end | Driven | Every run |
|---|---|---|---|
| Single Race, standard | the 21 tracks, in Rookie, Pro or Elite; Kid Play | Copper Canyon, 4 laps, won | Copper Canyon driven; Golden Rule in Kid Play, Ship Shape in Rookie |
| Single Race with a Cyber Driver | Rookie | — | Rookie |
| Championship, **Rookie** | the 6 cups, in order from an empty profile: 1, 2, 3, 4, 5 and 6 cups open just what [TROPHIES.md](TROPHIES.md#what-opens-what) says, the last one Pro | the first two races of Gold Rush (10 points, then 1 for the last place: 11 in the table) | the 6 cups from an empty profile |
| Championship, **Pro** | the 6 cups; the last one opens Elite | — | the sixth cup |
| Championship, **Elite** | the 6 cups; the last one opens the video of the Grand Champion | — | the sixth cup |
| **Legend** championships | the 6 cups in Rookie, Pro and Elite; the Wild Card in Elite | — | Mardi Gras in Elite |
| Wild Card Cup | Rookie, Pro, Elite | — | Elite |
| EA Cup (6 races) | Rookie, Pro, Elite; opens the EA Sports Car | — | Elite; in Rookie, that six cups open it |
| Championship with a Cyber Driver | one cup in each class | — | Rookie, gold as a team |
| Not winning | second place in each class: silver, nothing opens | — | Rookie |
| Fast Track (a short total time opens Pro) | one player, two players | — | two players |
| Time Trial | Rookie | 4 laps | Rookie |
| Showdown | Rookie | 1 lap | Rookie |
| Two players: Single Race standard, as a team, each with a Cyber Driver | Rookie | Copper Canyon, 4 laps on a split screen, each player with a controller: first and second | the three; the driven one |
| Two players: championship standard, as a team, each with a Cyber Driver | Rookie | — | the first two |
| Two players: Time Trial, Showdown | Rookie | — | both |
| The nine hidden vehicles | each picked up by driving through it, in a race of the class it asks for; on the track no more afterwards | | all nine, and found again on the memory card |
| Showcase | the four videos, whole, the Grand Champion's included | | 7 s of each |
| Hall of Champs | opens and closes, with the cups won | | yes |
| Memory card | saved when the game asks, also over an older save; loaded by itself when the console is switched on again | | yes: progress, records and both sums |
| Password | the one of six Rookie cups typed into a new profile: the same progress | | yes |

That is 50 championships (159 races) and 22 single races, besides those of
`nrtests`, without one that stopped. The driving program is a poor driver: in
narrow bends (Night Flight, Circus Minimus) it gets stuck against a wall, so most
tracks have no driven race. Not offered, as in the original: championships in
Kid Play, a cup, class or Legend that is not open yet.

**Still open**: whole races driven by a person in a window (all modes, two
players above all); Race Options other than the defaults; a comparison with a
real console (the one with another emulator cannot tell where both are wrong).

## Native race checkpoint

### The cars without the interpreter (2026-12-28, `claude-features-v4`)

Everything the update of the cars calls (steering, engine, springs, walls,
ground, contact between cars; [NATIVE.md](NATIVE.md#the-cars-2026-12-28))
runs through the instruction-level models with `--native-trials`. Same
scripts, the same pictures:

| Script (5,600 frames) | Trial instructions | Before | Refused | Frame 5,600 |
| --- | ---: | ---: | ---: | --- |
| Single player | 110,964,610 | 145,648,291 | **0** | `6FA475B2` |
| Two players, earlier start | 115,652,314 | 148,277,699 | **0** | `EB4EC43C` |
| Two players, later start | 113,880,105 | 145,657,319 | **0** | `B35925F2` |

Single player: 92.0% fewer interpreted instructions than the stock engine.

### Model-only routines (2026-12-22, merged as `21aac88`)

`src/native/geometry_paths.c` and `src/native/race.c` were register-level
translations of 28 game routines; they were removed (and replaced by stubs
in the history). Those routines now run through the instruction-level
models decoded from the user's disc (`MODEL_ONLY` in `scripts/gen_steps.py`;
`step_ranges.c` unchanged). Same scripts:

| Script (5,600 frames) | Trial instructions | Calls | Refused | Frame 5,600 |
| --- | ---: | ---: | ---: | --- |
| Single player | 145,648,291 | 2,989,691 | **0** | `6FA475B2` |
| Two players, earlier start | 148,277,699 | 2,980,078 | **0** | `EB4EC43C` |
| Two players, later start | 145,657,319 | 2,935,267 | **0** | `B35925F2` |

Interpreted instructions are unchanged (stepped instructions are not
counted); fewer calls because the removed routines no longer register
entries. Frames are byte-identical with `--native-trials` in the
single-player and two-player races. The headless single-player race takes
13.2 s instead of 12.2 s (about 8 % slower): the models run the wait loops
that race.c skipped to the next event.

### Event horizon (2026-12-21, merged as `89266c5`)

Same scripts, measured after the [event horizon](NATIVE.md#event-horizon-2026-12-21):
events are dispatched right after the instruction that reaches them, and
native routines that touch only memory run across events that cannot be
observed. Stock and trial paths give the same checksum for each script.

| Script (5,600 frames) | Stock instructions | Trial instructions | Calls | Refused | Rate | Frame 5,600 |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| Single player | 1,388,687,332 | 173,260,906 | 7,447,141 | 91,161 | 1.22% | `6FA475B2` |
| Two players, earlier start | 1,383,200,750 | 177,042,226 | 7,799,948 | 94,563 | 1.21% | `EB4EC43C` |
| Two players, later start | 1,382,487,033 | 174,540,979 | 7,689,214 | 92,240 | 1.20% | `B35925F2` |

Single player: 87.5% fewer interpreted instructions than the stock engine,
refusals down from 9.66% to 1.22%. The run without overrides also ends on
`6FA475B2`. Over the one-lap race to the results (14,460 frames) the frames
and RAM stay identical at six points; trials interpret 902,612,660
instructions instead of 3,897,377,486 and refuse 1.06% of calls.

### Zero refusals: instruction-level models (2026-12-21, merged as `89266c5`)

The [instruction-level models](NATIVE.md#instruction-level-models-passo-2026-12-21)
continue in C every call a routine-level native declines. Same scripts:

| Script (5,600 frames) | Trial instructions | Refused | Frame 5,600 |
| --- | ---: | ---: | --- |
| Single player | 145,648,291 | **0** | `6FA475B2` |
| Two players, earlier start | 148,277,699 | **0** | `EB4EC43C` |
| Two players, later start | 145,657,319 | **0** | `B35925F2` |

Single player: 89.5% fewer interpreted instructions than the stock engine
(1,388,687,332). One-lap race to the results: identical frames and RAM at six
points, 817,035,585 interpreted instructions instead of 3,897,377,486
(79.0% fewer), 0 refused calls.

### Before the event horizon

Measured on 2026-12-17 with the work recorded in `a34f8af`, before the
subsequent main-branch fixes. The 5,600 frames include boot, menus and the
start of racing. Both the stock and trial paths reproduced VRAM checksums
`9B2E1255` at frame 400 and `50A0F62F` at frame 5,600.

| Single-player comparison | Operations left after handwritten C99 | Refused calls |
| --- | ---: | ---: |
| Stock engine with the standard decoder | 1,391,407,679 | 0 |
| After seven partial conversions | 212,573,282 | 1,152,554 |
| After bounded serial and CD calls | 208,932,919 | 922,672 |

Of 9,550,978 attempts, **9.66%** declined. The last change avoided 229,882
declines and 3,640,363 operations. The cumulative **84.98%** reduction
measures dynamic instructions on this script. It gives no estimate of
frame rate or how much of the story is playable. Reaching 90% requires
removing another 69,792,152 operations under the same checks.

The paired private AOT build interpreted zero instructions and executed
208,932,919 translated operations at 82,944 addresses. The [manual-only
check](NATIVE.md#headless-race-trials) still stops during boot.
Disabling all overrides yielded 1,619,062,958 instructions and a different
final checksum (`B44C90EC`). The cause is identified: the native BS decoder
output is bit-identical, but its time model differs per call from the
original routine (D11, see [the BS decoder timing audit](FORMATS.md#bs-decoder-timing-audit)
and [NATIVE.md](NATIVE.md#verification-result-race-2026-12-18)).
It is a documented approximation, not a defect. Keep excluding that run
from the matched comparison.

### Two-player observations

Both scripts reached split screen with two active vehicles using the
interpreter-backed profiler. Both matched the boot checksum. Since
2026-12-18 the game data tests run both scripts and hold their final
checksums as golden values. The stock and trial paths give the same
checksum for each script.

| Input timing | Attempts | Refusals | Rate | Frame 5,600 |
| --- | ---: | ---: | ---: | --- |
| Earlier start | 9,834,179 | 936,555 | 9.52% | `9A4F5F9C` |
| Later start | 9,672,284 | 923,930 | 9.55% | `18A8AAB2` |

The lower percentages coexist with more refused calls than in single
player. Neither script establishes full-race or multiplayer AOT coverage.

## 1. Validated in practice

| Item | How it was validated |
|---|---|
| Image identification and error messages | automated tests with a synthetic image (missing file, CUE pointing at a missing BIN, unsupported track, disc without the executable) and with the real image (status OK) |
| Boot without BIOS (HLE kernel) | the original executable runs from its entry point to the race |
| Legal screen, EA logos, intro video (MDEC/WVE) | screenshots inspected; MDEC input identical between the original and native decoders |
| Title, main menu, mode/car/track selection, loading screens (LSC) | screenshots; scripted input of the tests |
| Race: countdown, 3D, AI cars, HUD, minimap, speedometer | screenshots at frame 5 600 (lap 1/4, position 6/6, accelerator pressed) |
| Audio | SPU output (music, effects) recorded to WAV and checked by amplitude; **not** compared with a hardware recording |
| Memory card | automatic creation and formatting of the `.mcd` image; Game Options > Load and Save: "Save Not Found" on an empty card, "Saved Successfully", the directory entry `BASLUS-01068NASCRMBL` written to the image, "Save Found" and "Loaded Successfully" in a new session (0.3.2; automated test for the save) |
| Native BS decoder | 498/498 calls bit-exact over the logos and intro (`--verify-natives`), see [NATIVE.md](NATIVE.md) |
| Determinism | two identical runs produce the same VRAM (automated test) |
| Unimplemented features | none triggered in 6 000 frames from boot to the race (`nr_unimplemented` report) |
| Performance | ~214 frames/s without a window (6 000 frames, boot to race, in 28 s on one x86-64 core of the build machine) — about 3.6× real time. Slower than 0.2.0 (~290 frames/s) because of the memory-timing and instruction-cache model |

### Validated on the branch `claude-features-v9` (2027-01-01)

| Item | How it was validated |
|---|---|
| Save states | `nr_savestate_tests`: what comes back and what does not (the cards), the order, the automatic one and the one before, damaged files, another build, another disc. In a race with the disc (`nrtests`, part `controls`): 90 fields after opening a state RAM and video memory are, byte for byte, those of the race that went on |
| Dialogs | every answer by keys and by the mouse, and the layout in 17 languages and five window sizes (`nr_savestate_tests`); the real window program (Direct3D 11, hidden) through six sessions with `NRENGINE_TEST_UI`: save and stay, closing the window with and without a state saved, closing it while the question is open, open, close without saving, back to the game. Not tried: a hand on a real mouse or controller |
| Textures | each page of `MC1` and the six vehicles compared with the video memory of a race: all texels and all palettes of the track found where [TEXTURES.md](TEXTURES.md) says; names compared with `--dump-assets`. The descriptions are by eye |
| Texts of another translation in a snapshot | `nr_mod_security`, and menu snapshots: one made with an older version of the translation shows the new texts on the next screens; one made without a translation stays readable, in English, until the game loads its menus again |

### Validated on the branch `claude-features-v9` (2027-01-02)

Faults the user saw with their own settings, each measured before and after:

| Item | How it was validated |
|---|---|
| Wheels of distant cars | the places read from the game compared with 22,000 wheels it placed itself, on cup cars, trucks, legends and the ten bonus vehicles: 1 cm apart, 4 to 9 cm in height; every car beyond 41 m has four wheels (`nr_geometry_tests`, and four races with the disc) |
| Rear-view mirror in widescreen | the picture beside the one at 4:3: same size, same content, inside its frame (446 pixels wide at 960 lines, 597 before); `nrtests` ("pgxp frame") |
| Shadows on the curved ground | consecutive pictures compared after following the camera, 24 pictures of Bad Lands 3: 20 patches that came or went, the largest 1,061 pixels, before; 6 after, none above 86, which are there with the game's own ground too. Shadow maps: none. Vulkan and Direct3D 12 |
| Drawing on a thread | speed and pictures in [GRAPHICS.md](GRAPHICS.md#drawing-while-the-game-runs); `nr_drawer_tests`; the real window program, hidden and slowed down, through eight sessions: films and menus from the start, pause, save and open a state, close (Vulkan with DLSS, Direct3D 12 and 11; Direct3D 9 takes turns). Not tried: a whole race at full speed, which takes more of the card than a test may |
| Renderers | `nr_render_check`: 27 scenes with the six renderers and 10 with DLSS, FSR 2 and FSR 3, all in one process, without a failure at the end. Two scenes failed in the first run, because a renderer kept something from the scene before: `mirror` stayed without effects, and `hud_cas9` (known since 2026-12-28) had the HUD at another size. Both corrected |
| The game | `nrtests` with the disc: 7,335 checks, the golden VRAM checksums unchanged |

### Validated on the branch `claude-features-v8` (2027-01-01)

| Item | How it was validated |
|---|---|
| The game runs as on a reference | `scripts/ref_compare.py` against DuckStation with the console's BIOS, after every step of the race: 1,400 steps of a Single Race (also with the native routines), Time Trial, split screen, a DualShock with stick, D-pad and motors, 300 steps on **each of the 21 tracks**, the Gold Rush championship to its records, the menu's music: the same ([numbers](TESTS.md#against-another-emulator-ref_comparepy)) |
| The game's program is not written to | `nrtests` compares its 632,160 bytes in RAM with the disc; fails with the kernel as it was before |
| DualShock | the protocol byte by byte (`nrtests`, `controllers`); the twelve actions of a race, the stick at two distances, the motors (`controls`); against the reference; buttons, sticks and motors of a virtual controller through SDL (`nr_sdl_tests`) |
| Two players, a whole race on the split screen, each with a controller | four laps, first in 260.23 s and second in 298.45 s (`drive2p`) |
| The nine hidden vehicles | picked up, unlocked, gone from the track, on the memory card (`hidden`) |
| Texture filter `edges`, films, Lanczos, television | unit tests (`picture filters`); the renderers against each other in the new scenes `edges`, `edges_scene`, `lanczos`, `lanczos_small` and `crt`; the same five moments of races and two menus beside DuckStation's pictures, the films by the clock ([GRAPHICS.md](GRAPHICS.md#compared-with-duckstation)) |
| Rear-view mirror | a unit test that fails with the old code; six renderers agree in the new scene `mirror`; DLSS and FSR 3 measured with it ([GRAPHICS.md](GRAPHICS.md#validation-2026-12-28-1)) |
| The track of the race | a unit test; a copy of a player's memory card: before, a second track was loaded during the race, now only the one of the race |
| Linux: Debian 13, Ubuntu 26.04 | build, CTest, the suite with the disc, OpenGL against Vulkan, the package ([TESTS.md](TESTS.md#linux)) |
| Sanitizers with the disc (GCC on Linux, address and undefined behaviour) | start, a race, a race of two players, memory card, every button, scenes drawn with OpenGL and Vulkan: two shifts of negative numbers, rewritten; nothing else |
| The effects and the 3D built again on every track | two moments of a driven race on each of the 21 (`tests/track_cases.txt`), with preset `high`, the 3D built again and three kinds of rays: Direct3D 11, OpenGL and Vulkan within the limits of Direct3D 12 in all 42, at most 5 pixels of 307,200 off by more than 8 of 255. The pictures looked at, eight of them beside the console look: no fault seen. Moments, not whole races |
| Tests | `nrtests` with the disc and `NR_TEST_GEOMETRY=1` 9,321 ok (7,007 without it, before the picture filters), zero failures, the older reference values unchanged; CTest 12/12 (GCC Release, warnings as errors) and 13/13 on Linux; the changed files compile with MSVC (`/W3 /WX`) |
| Not run | a real controller, a person driving whole races, Windows 11 (this computer has Windows 10), a real graphics card on Linux, a real console |

### Validated on the branch `claude-features-v7` (2026-12-31)

| Item | How it was validated |
|---|---|
| Every game mode to its end | [Game modes](#game-modes) |
| Results, points, records, unlocks, memory card, password | five new runs of `nrtests` with the disc ([TESTS.md](TESTS.md#with-the-users-data-nr_disc)): 6,784 ok, and 8,894 with `NR_TEST_GEOMETRY=1`, zero failures. The reference values of the nine runs that have one are the same with the native routines and without them; the four older ones did not change |
| Tests without the disc | CTest 12/12 (GCC Release, warnings as errors); the new files compile with MSVC (`/W3 /WX`) |
| Not run | Linux and the `.deb` ([TESTS.md](TESTS.md#linux)), Windows 11: this computer has Windows 10 |

### Validated on the branch `claude-features-v6` (2026-12-31)

| Item | How it was validated |
|---|---|
| Lap and place of the players (telemetry, cheats) | the scripted race of four laps at nine moments and a two-player race: as on the screen, where the old addresses showed another racer's lap; a race with a memory card: `6/6` on the screen, 6 now, 3 before; two grids made for the test, with the records in other places |
| Lost truck (`game.lost_truck`) | chosen in the menu, in its three classes, with its own picture, name and number; driven in a race; the other trucks unchanged |
| Lost lines (`game.lost_lines`) | a race in which a rival is put before the player every two seconds: one line, from the right clips, and no second one within 21 s; the rules one by one without the game |
| Both off | the regression images are the same: `nrtests` 6,864 ok with the disc and `NR_TEST_GEOMETRY=1`, CTest 12/12 (GCC Release, warnings as errors) |
| Launcher | both options in the Advanced tab, in English and Portuguese; every control and choice explained in every language (`NRLAUNCHER_TEST_AUDIT`) |
| Not run | whole races by hand with either of them; every line by ear |

### Validated on the branch `claude-features-v5` (2026-12-30)

The faults of the user's six recordings of replays ([CHANGELOG](../CHANGELOG.md)).
Every frame of the recordings (157,972, of them 72,001 different pictures)
was searched by a program for what shows for one picture only; the strongest
of these places were looked at. The same faults were then made again on this
engine without a window, with the user's settings, and each picture compared
with the console's own of the same field.

| Item | How it was validated |
|---|---|
| Cuts of the camera, results panel, prizes, backdrop, light, detail of the ground | a driven race of four laps on Copper Canyon and its replay, and parts of races on two more tracks (city at night, valley), before and after; the shield begins and ends in the same field as on the console |
| Flashes left | blocks of the picture that flash in ours and not on the console, the user's settings, 220 fields: 365 to 230 (valley), 253 to 168 (city); those looked at are posts and fences passing by |
| Tornado, smoke, fire | the tornado, and each other prize, set off in a driven race, each picture beside the console's own of the same field: city at night (every prize; the tornado passing behind a bridge) and valley by day (the tornado); every picture of 40 to 80 fields in a row for what shows once only. Not judged in a window yet |
| Tests | CTest 12/12 (GCC Release, warnings as errors; new cases in `scene`, `geometry` and `unit`); `nrtests` 6,562 ok with the disc and `NR_TEST_GEOMETRY=1`, golden values unchanged |
| Renderers | `nr_render_check`, each case in a process of its own: 20 of 20 scenes within their limits; DLSS, FSR 2 and FSR 3: 8 of 8. `hud_cas9` fails after `hud_cas` in the same process and passes alone, before these changes too (Direct3D 9, not looked into) |
| CI | green at `852a3d4`: GCC on Windows with the launcher, the engine and every renderer; GCC on Linux, also with the sanitizers; MSVC; CodeQL |
| Not run | whole races in a window, the other tracks, split screen by eye, other graphics cards |

### Validated on the branch `claude-features-v4` (2026-12-28)

| Item | How it was validated |
|---|---|
| Limits of the processor and the graphics card | unit tests with a simulated card at 25, 50 and 75%; the game's own program, hidden and in slow motion, with Direct3D 12 and OpenGL on an RTX 3060; the processor limit gives 4, 8 and 12 of 16 logical processors. Not run: a whole race at full speed with a limit, Linux, Radeon and Arc |
| Explanations in the launcher | every control and choice of every page, with all renderers, in the 17 languages: none missing (`NRLAUNCHER_TEST_AUDIT`) |
| 3D sound with two players | each voice placed around the camera of the player it is played for: unit tests (`audio3d`: the halves of the room, occlusion per listener), the two-player scripts with the disc, and the measurements in [AUDIO.md](AUDIO.md#split-screen); one-player sound identical byte for byte. Not judged by ear yet |
| Vulkan renderer | 20 scenes against Direct3D 11, 8 scenes with DLSS, FSR 2 and FSR 3 against Direct3D 12, a texture pack, Khronos' validation layer, window sizes and restarts ([numbers](GRAPHICS.md#vulkan)), on Windows with an RTX 3060. Not run: Linux, Radeon and Arc, a whole race at full speed |
| Tests | `nrtests` 6,555 ok with the disc and `NR_TEST_GEOMETRY=1`, golden values unchanged; CTest 12/12 (GCC Release and Debug, with and without Vulkan), 11/11 (MSVC, also with AddressSanitizer) |

### Validated on the branch `claude-features-v3` (2026-12-28)

DXR and the tests within a quarter of the computer; times and load in
[TESTS.md](TESTS.md#measured-2026-12-28).

| Item | How it was validated |
|---|---|
| Tests | GCC 16.2 Release and Debug: CTest 12/12; MSVC 19.52: 11/11, also with AddressSanitizer; warnings as errors (not in the AddressSanitizer build); CI green at `e29d12a` |
| Game regression | `nrtests` 3,139 ok with the disc and `NR_TEST_GEOMETRY=1`, zero failures, golden values unchanged; 18,753 covered instructions, zero mismatches; zero refused native calls in the three race scripts, with the instruction counts of 2026-12-22 |
| Renderers | `nr_render_check`: 15 scenes on four tracks, 63 pictures, all five GPU renderers, zero failures ([numbers](GRAPHICS.md#validation-2026-12-28)); the same pixels in three runs |
| Load | processor peak 25%, graphics card peak 21% (one second) |
| Package check | `scripts/check_package.py`: 281 files, no game data; the launcher pictures of 2026-12-27 were reviewed and their SHA-256 recorded |
| Not run | `scripts/limit.py`, `nrtests` and `nr_render_check` on Linux; DXR on Radeon and Arc |

### Validated on the branch `claude-features-v3` (2026-12-27)

Scene effects, anisotropic filtering, dynamic resolution and draw batching;
see [GRAPHICS.md](GRAPHICS.md#scene-effects).

| Item | How it was validated |
|---|---|
| Tests | GCC 16.2 Debug and Release with warnings as errors: CTest 12/12 (new: `scene`, `geometry`); MSVC 19.52: 11/11, also with AddressSanitizer, and the four Direct3D renderers compile with `/W3 /WX`; `nrtests` 3,139 ok with the disc and `NR_TEST_GEOMETRY=1`, golden values unchanged |
| Effects off | same pixels as the build before them, renderer by renderer: [GRAPHICS.md](GRAPHICS.md#validation-2026-12-27) |
| Effects on | screenshots on Copper Canyon (race also on three more tracks: city at night, hills, beach): race, start, results, pause, menus, split screen, widescreen, rain, snow, `.hdr` sky, `.cube` table; the five GPU renderers compared with each other |
| Dynamic resolution | RTX 3060: 4× with `ultra` stays at 4× (the emulation takes 12 ms of each frame, the drawing 1 ms); 8× with SSAA 2× and MSAA 8× goes down to 4× on Direct3D 12, where the drawing took 33 ms, and to 7× on Direct3D 11 |
| The 3D built again, probe, rays | [GRAPHICS.md](GRAPHICS.md#validation-2026-12-27); AddressSanitizer found a value read before it was set in the curved patches, fixed |
| Not run | Linux, other graphics cards, the other 17 tracks, whole races with the new geometry |

### Validated on the branch `claude-features` (2026-12-22)

AMD FSR 1.0 and AMD FidelityFX CAS work on the GPU renderers in builds made
with AMD's code (`-DNR_FSR=ON`, `-DNR_CAS=ON`; see
[GRAPHICS.md](GRAPHICS.md#amd-fsr-10-and-amd-fidelityfx-cas)).

| Item | How it was validated |
|---|---|
| Tests | GCC 16.2 Debug with warnings as errors, with and without the AMD code and with the Steam Audio backend: CTest 10/10 (new: `chd`, `assets`, `audio3d`), `nrtests` 984 ok, 3,136 ok with the disc and `NR_TEST_GEOMETRY=1` (golden values unchanged; the race checks speed, lap, six cars, the camera and the placed voices); MSVC Debug with and without the AMD code (no SDL frontend): CTest 9/9, `nrtests` 984 ok |
| Shaders | compiled offline (`glslangValidator`: GLSL 4.20 and 3.30 + extensions; `D3DCompile`: `ps_3_0` CAS, `ps_4_0`, `ps_5_0`) and by every renderer at start on an NVIDIA GeForce RTX 3060 (Windows 10) |
| Picture | title screen 320×240 in a 960×720 window: FSR 1.0 aligned with bilinear and sharper; CAS sharper; Direct3D 10/11/12 equal to OpenGL (FSR within 3/255, CAS identical), Direct3D 9 CAS within 16/255; combinations with widescreen, PGXP, scanlines, CRT, internal resolution 2 and a picture larger than the window (FSR not applied) |
| Race in a window | scripted 5,600 frames with `pgxp = 1`, `widescreen = 1`: OpenGL + FSR, Direct3D 12 + CAS, Direct3D 11 + FSR at 2×, Direct3D 10 + CAS and Direct3D 9 + CAS correct |
| Direct3D 9 with PGXP | the 3D textures were corrupted (per-primitive attributes interpolated with perspective, Shader Model 3 has no `nointerpolation`); `ps_prim` now rounds them. Same frames as Direct3D 10 within CAS's exact-path differences (mean 0.08/255); without PGXP identical to before |
| CHD images | the user's disc converted with MAME `chdman` 0.289 (default codecs `cdlz,cdzl,cdfl`, and `cdzl` only): all 111,075 raw sectors equal to the `.bin`, ECC rebuilt on 110,921 data sectors; `nrtool verify` 108/108; the game tests from the CHD: 1,014 ok, golden values reproduced; synthetic CHD (LZMA, FLAC, stored pregap) equal to its `.cue`/`.bin`; a window race from the CHD (Direct3D 11, texture pack) equal to the same race from the `.bin` pixel for pixel |
| Texture packs | dump of a scripted race: 259 pictures; a red player car (`<index>.png`) drawn on the software renderer and in windows on OpenGL, Direct3D 9, 10, 11 and 12 (frame 5,590: the GPU renderers equal to each other, Direct3D 9 within 0.03/255) |
| Sound and music packs | 29 sound effects replaced from the menus on; all 7 `.AV` music streams replaced; test tones of 440 / 660 Hz came out at 439.75 / 659.75 Hz (music rate measured: 14,262 Hz) |
| 3D audio | unit tests (`audio3d`); scripted race with headphones and full ray tracing on both engines (own, Steam Audio 4.8.1): menus identical to the console's output, ears decorrelated in the race (0.94 → 0.77–0.85), no non-finite samples; 5.1 with upmix fills six channels; window run on Direct3D 11 at 48 kHz; measured cost (Release): 159 rays per racing frame at 0.69 µs each, whole processing 1.13 % of one core, on a thread of its own (the race is no longer slower than with the console's audio; output identical byte for byte), see [AUDIO.md](AUDIO.md#measured-cost-2026-12-22) |
| RAM: cars, cameras, sound | six cars in the object pool, camera position and orientation (equal to the rotation the game sends to the geometry coprocessor; the car on the camera's axis), 660 voices mapped to their records, 217/217 placed voices panned to the emitter's side; two-player race: both cameras |
| Track mesh | `TSEG` decoded on all 21 race tracks; drawn vertices match decoded ones exactly; projection on the screenshot lands on road edges and rails |
| Launcher | Advanced tab lists the mods found (English and Portuguese screenshots); switching two on and one off and saving writes `mods.load` and keeps the other entries |
| RAM map | speed at car `+0xCC` follows the speedometer (105 vs 104, one frame later), lap counter 0 → 1 → 2 with the HUD; checked by the race test ([RAM_MAP.md](RAM_MAP.md)) |
| Formats | `nrtool cpag`: 171/171 pages of `GLBLDATA.PSX` and 13/13 of `JT3.TRK` (2 in 8-bit `PDAT`); `nrtool ctrk`: JT3 114, BB1 970, GR1 727, BL1 552 points |

### Validated on the branch `claude-fixes-6` (2026-12-22, merged as `21aac88`)

| Item | How it was validated |
|---|---|
| Tests | GCC 16.2 Debug with warnings as errors: CTest 7/7, `nrtests` 984 ok without the disc and 3,123 ok with `NR_TEST_GEOMETRY=1` (the direct tests of the removed routines went with them), zero failures; MSVC Debug: CTest 6/6, `nrtests` 984 ok |
| Golden values | unchanged: `boot400=9B2E1255`, `race5600=6FA475B2`, `race2p_early5600=EB4EC43C`, `race2p_late5600=B35925F2` |
| PGXP | 5,600-frame race: 1,413,742 polygons precise, 2,849 partial (2,596 with an estimated depth); 99.87 % of the textured 3D area drawn with precise positions and perspective; 33.2 s headless against 25.1 s without PGXP; console VRAM unchanged (data test) |
| Widescreen | screenshots of the single-player and two-player races and of menus: HUD in proportion, billboards narrowed, menus and loading at 4:3, no holes at the edges (29.5 % of the outer-eighth pixels filled in against the 4:3 view tests) |
| No game code | routine signatures are CRC32 only; `geometry_paths.c` and `race.c` removed with byte-identical frames; history rewritten with stubs |
| Renderers | built with GCC and MSVC; every GPU renderer run in a window on Windows 10 (NVIDIA): PGXP, widescreen, FSR 1.0 / CAS (A/B captures), mask bit pixel-identical to software at 1× |
| Performance | 5,600 frames headless: 23.2 s (241 frames/s) without enhancements |

### Validated on the branch `claude-fixes-5` (2026-12-21, merged as `89266c5`)

| Item | How it was validated |
|---|---|
| Tests | GCC 16.2 Debug with warnings as errors: `nrtests` 920 ok without the disc and 12,462 ok with `NR_TEST_GEOMETRY=1`, zero failures; MSVC Debug builds without warnings, CTest 6/6 |
| Instruction-level models | `nr_step_check`: 18,753 covered instructions, zero mismatches against the interpreter; zero refused native calls in all three scripts and over the one-lap race |
| CI | Security and regression and CodeQL green on `main` at `89266c5` |
| Golden values | changed by the exact event dispatch: `race5600=6FA475B2`, `race2p_early5600=EB4EC43C`, `race2p_late5600=B35925F2` (`boot400` unchanged). Stock, trial and no-override runs agree on the single-player value |
| One-lap race to the results | frames and RAM identical with and without the native routines at frames 5,200 to 14,450 |

Not validated in this release: **full races of several laps** (a one-lap
race to the results was validated on 2026-12-19, see below), championship, two-player races through results,
every track and car, options, help screens and credits, saving/loading a
championship. These paths use the same core and did not trigger missing
features, but they were not walked through systematically.

### Validated on the branch `claude-fixes-4` (2026-12-19, merged as `6860830`)

| Item | How it was validated |
|---|---|
| Tests | GCC 16.2 (default, test hooks, NR_AUDIT) and MSVC with warnings as errors; CTest 7/7 and 6/6; `nrtests` 920 ok without the disc, 949 ok with it, 12,398 ok with `NR_TEST_GEOMETRY=1`; GitHub CI green on `main` |
| One-lap race to the results | Race Options > Laps = 1 (the game allows 1 to 8), Single Race on Copper Canyon, scripted accelerator with periodic vehicle resets: the race ends on the results screen (14,500 frames from boot) and Exit Race is confirmed. With and without the native race routines the frames are identical (5,200 to 14,450) and both read 35,034 CD sectors |
| Native routines over that race | 950,290,828 interpreted instructions against 4,014,625,536 for the standard engine (76.3% fewer) over boot, menus, race and results |
| Player test build | `NR_NATIVE_TEST_BUILD=ON`, Release, Direct3D 12 on an NVIDIA RTX card: a full race played by hand to a win, 24,020 frames, 9.54% refused native calls, no audio samples dropped. The user reported no input lag and no audible crackles |
| CPU overclock with native routines | x4 declined 97.8% of the calls (x1: 9.5%) and slowed the session to about 8 fps in a Debug build with debug logging; the test build fixes x1 |
| Memory card made in play | image checked frame by frame (header, directory checksums, `BASLUS-01068NASCRMBL`, one block, `SC` header, title "NASCAR RUMBLE"); the game reports "Save Found" and "Loaded Successfully" |
| Minimap | dot placement traced to `8004274C`; see [original behaviour](#original-behaviour-reproduced-on-purpose) |

### Validated on the branch `claude-fixes` (2026-12-15)

| Item | How it was validated |
|---|---|
| Build | Windows 10, MSYS2 UCRT64, GCC 16.2 + SDL3 3.4.22, `-DNR_WERROR=ON`: every program (launcher, engine, Direct3D 9/10/11/12, OpenGL, headless, tools, tests) builds without a warning |
| Tests | 7/7 CTest programs; `nrtests` 859 ok without the disc |
| Game regression | `NR_DISC` with the reference image: golden VRAM `boot400=9B2E1255`, `race5600=50A0F62F` reproduced; 880 checks ok (the one failure was the old "audio track not supported" disc test, rewritten for the new CUE support) |
| Disc | `nrtool verify`: 108/108 files match; the image was scanned: 111 075 Mode 2 sectors, 154 Form 2, no XA audio sector, one data track |
| Headless run | 1 200 frames from boot: intro video plays, no error, no halt |
| CD-DA / XA-ADPCM / multi-track CUE | synthetic tests in `tests/test_regressions.c` (the game uses none of them) |
| Crash report | a forced access violation produced the report with version, commit, module offset, log tail and the issue address |
| CI | every job passes on the branch (unit Linux/Windows, `windows-gui` with SDL3 and Direct3D, sanitizers with the fontconfig fix, CodeQL) |
| Features prepared then | DLSS, FSR 2/3/4: settings, GPU detection and launcher rows checked by tests and screenshots on an NVIDIA RTX card (they run since 2026-12-28, item 0b). FSR 1.0 and CAS work in builds with AMD's code; MSAA and FXAA since 2026-12-23 |
| Not run yet | the game on Linux, a crash on Linux, Direct3D device loss on real hardware |

### Validated in the development version (after 0.3.2)

| Item | How it was validated |
|---|---|
| Launcher font (NREngine Sans) | `nrtests` checks that the embedded font covers Latin-1, the UI punctuation and every string of the English, Portuguese and Spanish launcher tables, and that it is first in the font chain; screenshots (Xvfb) in Portuguese, English, Spanish (Argentina) and Japanese, the last one mixing the embedded font with Noto Sans CJK |

### Validated in 0.3.0

| Item | How it was validated |
|---|---|
| Launcher → engine | Linux (Xvfb, OpenGL via Mesa llvmpipe) and Wine (Direct3D 11): "Play!" starts the engine with a session token; starting `nrengine` directly opens the launcher; settings saved and read back |
| Launcher languages | screenshots in English, Portuguese, Spanish (Argentina), Chinese, Japanese and Korean with system fonts (Noto CJK); missing font → English with a message |
| Esc dialog | the simulation stops (no frames advance, audio paused); Yes is pre-selected with an arrow; No resumes; scripted test hook |
| OpenGL renderer | Linux, Mesa llvmpipe (OpenGL 4.5 core profile): logos, intro, menus and race at 1×–4× with AA |
| Intro speed | before: ~10.4 decoded frames/s; after: 14.8 frames/s (median 4.0 fields between frames; stream is 15 fps) |
| GTE | 1 150 hardware vectors of ps1-tests `gte/test-all` (all commands, flags, saturation): 0 differences |
| CPU memory timing | load costs calibrated from the hardware log of ps1-tests `cpu/access-time`; instruction cache modelled (256 lines × 4 words) |
| Physics step | from one race snapshot, the original step gives different results for CPU 1×, 2× and 4× (speedometer at field 5 600: 118, 131 and 128); with the steady 30 Hz step the pictures at fields 5 300 and 5 600 are **pixel-identical** for 1×, 2× and 4×, and the game keeps real time (150 game frames per 300 fields) |
| Generic controllers | HID descriptor parser and report decoding with synthetic descriptors (unit tests); device listing and binding capture in the launcher with SDL joysticks. **No physical controller was available** |
| `.deb` package | built with CPack (Ubuntu 24.04, x86-64), metadata and contents inspected with `dpkg-deb`, installed with `dpkg`, launcher started from `/usr/games` with settings in `~/.config/nrengine` and data in `~/.local/share/nrengine`, game started from it (OpenGL) and closed with the Esc dialog, package removed. The build machine's SDL2 was built from source, so the package was built with the fixed dependency list (`-DNR_DEB_SHLIBDEPS=OFF`) and installed with `--force-depends`; installing with `apt` on a clean Debian/Ubuntu system was not possible here (no package mirror reachable) |
| Windows build | cross-compiled with llvm-mingw; launcher and engine run under Wine |

### Validated in 0.2.0

| Item | How it was validated |
|---|---|
| Videos without audio drift | video frames of 566 k cycles (= 33 868 800 / 59.817); 0 audio blocks dropped in the window |
| Frame-rate modes | original; 20/30 limit only presentation; 60: ≈59 fps measured in the race with CPU ×3 and instant GPU |
| Silent Hill-style disc selection | automated tests (`[discsel/overlay]`) |
| Anti-aliasing up to 16x | real supersampling (4×4 samples); automated test of edge coverage and exact interior colour |
| 1× renderer = console | automated test: replay at 1×/15-bit gives VRAM identical to the console rasteriser |
| Enhancements do not change the game | console VRAM after 5 600 frames identical with and without 2× + AA 16x + 24-bit + bilinear + PGXP + CRT + ACES (disc test) |
| Translation (mods/Language) | menus shown with translated texts (screenshot); RAM range 0x6000–0xBFFF stays zero without mods (disc test) |
| User image never changed | automated test: after replacing a file with a larger one (virtual sectors), the image file is byte-identical |

## 2. Physics and collision: what was found

The reported symptoms — cars too heavy at some points and too light at
others, collisions where nothing is visible, falling where there is still
road — were investigated in 0.3.0:

1. **The vector unit is exact.** All geometry, projection and lighting maths
   of the game goes through the GTE, which now matches the hardware on 1 150
   recorded test vectors. Collision and physics code is the game's own MIPS
   code, executed as is.
2. **The game's simulation step depends on how long each frame took.** The
   race measures every frame in 1/300 s ticks, averages the last four values
   and passes the result (up to 25 ticks) to the vehicle, camera and collision
   code. Measured from the same race snapshot, changing only the emulated CPU
   speed changed the car's speed by more than 10 %. On the console the step
   varies with scene complexity, so the car's behaviour varies along the track,
   and a long step lets the collision probes jump further between tests —
   consistent with phantom contacts and falling through thin road sections.
3. **The emulated CPU was faster than the console.** Before 0.3.0 every
   instruction cost one cycle; memory wait states and instruction-cache misses
   are now modelled from hardware measurements, so frame times (and therefore
   steps) are closer to the console's.
4. **Steady physics step (new, on by default).** The engine makes the game
   wait inside its own frame-timing routine until a fixed step has passed
   (1/30 s, or 1/60 s in the 60 fps mode) and hands it exactly that step. The
   result is the same handling at every point of the track and on every
   computer. `engine.physics_step = original` restores the console behaviour.

Read again on 2026-12-28, now with the routines themselves
([NATIVE.md](NATIVE.md#the-cars-2026-12-28)):

5. **The game cuts long steps in two, but not the collisions.** From 16 ticks
   on (1/19 s) speed, springs and ground are worked out in two halves; walls,
   the ground under the body and other cars are looked at once, at the end,
   and the test for a wall crossed on the way covers the second half only. The
   steady step of 10 ticks is never cut, so that test covers all of it.
6. **Collisions in shorter parts (new, off by default).**
   `engine.physics_parts = fine` moves and tests the cars in parts of 1/60 s.
   Measured with the car thrown at walls in 30 ways on four tracks: against
   parts of 2 ticks, the finest tried, it ends 0.73 m away after 5 steps
   instead of 1.19 m, and 1.43 m instead of 2.30 m after 15 (medians).
7. **Some places pull a car down.** Two flags of each face of the track say
   how high a car may be above it: 24 m on most of them, 6 or 4.5 m on 9 to
   20% of the road of three of the four tracks measured, none on the beach
   one. A car above it is put at that height and, if it was going up, starts
   to fall. It is the game's own rule, and a possible reason for "too heavy at
   some points"; with the steady step it happened once in two minutes of
   racing (30 s on each of four tracks), to the player's car after a jump.
8. **Nothing fell through.** The car was thrown at walls in 72 ways (25 to 90
   degrees, 180 and 200 mph, four tracks) with whole and with short parts, and
   in 48 of them with the console's own steps: 192 runs, and in none did it
   leave the track or fall below the ground. The spots that players reported
   were not among them, because no report names one.

What was **not** done: the cars' routines were not written again in C. They
run natively through the instruction-level models; most of them are the game's
tuning (tyres, engine, springs, what each surface and each prize does), and
writing that down line by line would be the translation that
[LEGAL.md](LEGAL.md) rules out. No comparison with a recording from a real
console was possible either. If a specific spot still misbehaves, a bug report with the track,
the lap position and `nrengine.log` helps.

## 3. Known differences and approximations

Each item may produce behaviour different from the real hardware.

| # | Component | Difference | Expected effect |
|---|---|---|---|
| D1 | CPU | memory costs per access type and an instruction-cache model are calibrated from hardware measurements, but the write buffer, data-cache (scratchpad) contention and multiply/divide latencies are approximated | frame times close to, not identical with, the console |
| D2 | CPU/DMA | the CPU is not paused during block DMA transfers (a model of one cycle per word changed the scripted race; reverted until there are console measurements, see pending item 4) | CPU×DMA order may differ in edge cases |
| D3 | GPU | estimated drawing time (no public per-primitive measurements); no texture-cache model | frame pace close, not cycle-identical |
| D4 | GPU | 16.16 interpolation by plane equations; edge rules checked, but no bit-exact guarantee on every triangle | 1-pixel/1-level differences possible |
| D5 | SPU | none since 2026-12-22: the reverb runs at 22.05 kHz between the 39-tap FIR filters that halve its input rate and double its output rate | — |
| D6 | Timers | the 1–2-cycle hold at 0000h after reset/overflow is not modelled; timer 0 HBlank sync approximated per line | deviations of a few cycles |
| D7 | CD-ROM | estimated seek times; CD-DA and XA-ADPCM are implemented but NASCAR Rumble uses neither (one data track, no XA audio sector), so they are covered only by synthetic tests; XA is resampled linearly to 44100 Hz (the drive uses a 6x interpolation filter) | approximate loading times |
| D8 | HLE kernel | reimplemented from documentation; the original BIOS `SysDeqIntRP` bug is not reproduced; minimal `DefInt`/threads semantics | only affects software relying on these details (not seen in this game) |
| D9 | Memory card | served at sector level by the HLE kernel with the retail event sequence, one sector per video field; on the SIO bus the card answers "not connected". A card file of another size is kept as `<name>.bak` and replaced by a new card; an unreadable file leaves the slot empty (never overwritten) | card access is faster than on the console; games accessing the card directly would fail (this one uses the BIOS) |
| D10 | Controller | digital pad and DualShock (sticks, configuration mode, motors); no neGcon, which the game knows too; the sticks' own buttons (L3, R3) are not sent: the game does nothing with them (tried). Physical controllers still unverified ([CONTROLLERS.md](CONTROLLERS.md#7-validation-status)) | — |
| D11 | Natives | native BS decoder time modelled linearly (+0.2 % aggregate over the 5 600-frame race; individual calls −7.7 % to +16 %, mean error 0.75 %) | slightly different video decoding pace; runs without overrides diverge (`B44C90EC`) |
| D12 | MDEC/DMA | data transferred at once; completion delayed by a model | — |
| D13 | Video | 4:3 presentation by default; interlacing not emulated (optional CRT effect) | presentation only |
| D14 | Enhanced renderers | widescreen changes what the game computes (the GTE projection while 3D is shown and, to match it, the game's horizontal view tests, which keep up to about 20 pixels past the edges; see [GRAPHICS.md](GRAPHICS.md#widescreen)); PGXP: polygons with unknown vertices drawn affine (0.13 % of the textured 3D area in the race); 60 fps mode changes the pace | only with enhancements on |
| D15 | Physics step | the steady step (default) changes the game's timing on purpose: heavy scenes run slightly slower instead of taking longer steps | `original` restores the console behaviour |
| D16 | Lost truck and lines | `game.lost_truck` puts a vehicle in the roster that the original never shows, in the place of a truck; `game.lost_lines` lets the narrator say six lines the original never says | none while they are off (default); the race itself is worked out the same with the lines on |

### Original behaviour reproduced on purpose

- **"VSync: timeout" at boot**: the executable disables interrupts
  (`SR &= ~0x401`, routine at `8009C1C0`) and then calls `VSync(1)`; with
  interrupts off the counter never advances and the library prints the
  warning. It is the original code's behaviour, not an engine defect.
- The native BS decoder reproduces the original's quirks (see
  [NATIVE.md](NATIVE.md)).
- **Minimap dots ahead of or behind the outline**: the routine at
  `8004274C` draws the track outline as a fixed picture, then places each
  car's 4×4 dot at `(3 × position) >> 16` from the car's own X/Z fields
  (+0x58, +0x60) through the rectangle helper at `8001AB58`. Only integer
  CPU operations are involved, recomputed every frame. Where the outline
  art does not follow that scale exactly, the dot drifts from it as in the
  original. With and without the native race routines the frames are
  identical (checked 2026-12-19 on a one-lap race).

### Emulation fixes recorded

- *Audit fixes (branch `claude-fixes`, 2026-12-15)*: 8/16-bit writes to the
  upper half of I_MASK changed the lower bits; the scratchpad was reachable
  through KSEG1 for 8/16-bit accesses and writes; LWL/LWR/LWC2/SWC2 ignored
  cache isolation; timer 1 was reset twice at each vblank edge; DMA block
  transfers of billions of words hung the emulator (now capped). Golden
  values unchanged. The full list is in [CHANGELOG.md](../CHANGELOG.md).

- *Tone mapping and colour grading (0.0.4-alpha01, presentation only)*: the tone
  curves were applied per channel to gamma-encoded values (ACES capped white
  at 75 %, crushed dark tones and shifted saturated hues) and the colour
  grade raised saturation with hard clipping, which made yellow, orange and
  cyan glare and black, grey and purple too contrasted. The curves now act on
  linear luminance, are normalised to white and never push a channel out of
  range; the grade keeps luminance and uses vibrance. Console VRAM is not
  affected; the boot400 and race5600 golden values are unchanged
  (9B2E1255, 50A0F62F, verified on Windows with the reference disc).
- *PGXP cache (0.0.4-alpha01, presentation only)*: entries never expired and the last
  of several vertices projected to the same pixel won, so polygons received
  depths from other vertices or from earlier frames. Entries now expire after
  two display flips and conflicting depths in the same frame disable the
  entry. Golden values unchanged.
- *PGXP and widescreen (0.0.5-alpha)*: the direct-mapped cache let the next
  frame's projections overwrite vertices still being drawn and dropped
  pixels with two depths; it is now open-addressed, keeps every vertex for
  four flips and several depths per pixel, follows derived vertices through
  the CPU and leaves 2D drawn over the 3D at the game's positions.
  Widescreen narrowed only the projection: the HUD was stretched, menus were
  distorted and the game's 4:3 view tests left holes at the edges; the HUD
  and billboards are now narrowed, menus shown at 4:3 and the view tests
  widened. Presentation only, except widescreen, which changes what the game
  computes. Golden values unchanged.
- *Audio output (0.0.4-alpha01, diagnostics)*: the opened output device and audio
  driver are logged. Investigation of a "no sound" report found the SPU
  producing sound, SDL3 consuming it at the device rate and the stream routed
  to the system default output device; no defect was found in the engine.
- *Memory card not detected (0.3.2)*: the game reported "No MEMORY CARD"
  even with a card image. Its card driver relies on the retail BIOS event
  sequence: `_card_load` reads 16 directory sectors and produces a HwCARD
  event for each one, the high-level SwCARD event comes before the HwCARD
  event of the last step, `_card_info` produces both, and calls made while
  the port is busy return 0. After starting a read the game ignores the first
  HwCARD event (the stale one from `_card_load`). The HLE kernel delivered a
  single event per operation, so the game kept retrying. The sequence now
  follows the BIOS behaviour documented by the OpenBIOS reimplementation
  (PCSX-Redux).
- *Seam in full-screen backgrounds above 1x (0.3.2)*: two 160-pixel textured
  polygons form the menu background; at high resolution the samples just left
  of x = 160 read texel 160 (outside the picture), giving a black or coloured
  line. Texture coordinates are now clamped to the last texel the console
  draws (`max - 1`) in the software, OpenGL and Direct3D renderers above 1x.
- *Launcher drop-down crash (0.3.1)*: opening any drop-down list closed the
  launcher on Windows. The open list drew item texts through pointers into the
  stack of the tab function that had already returned; the texts are now
  copied into the UI state. Reproduced and confirmed fixed with
  AddressSanitizer (stack-use-after-return) using `NRLAUNCHER_TEST_CLICKS`; an
  ASan run clicking every tab and control and an ASan run of the launcher plus
  1 200 frames of the engine report no errors.
- *Interruptible native time (0.3.0)*: the native MDEC decoder's modelled time
  (≈600 000 cycles) was added in one block, so CD-ROM interrupts falling inside
  it were serviced late and the game's streaming loop lost sectors; the intro
  ran at ~10 fps. The time is now consumed while interrupts are serviced.
- *CPU memory timing and instruction cache (0.3.0)*: this changed the game's
  timeline; the regression references were regenerated and the native decoder
  cost was recalibrated.
- *Video clock and periodic scheduling (0.2.0)*: the GPU/CPU clock ratio was
  PAL's; it is now the exact NTSC one (33 868 800 / 53 693 175). Periodic
  events are scheduled from their due time.
- *DMA restarted before the modelled completion (0.2.0)*: a new start write to
  CHCR while the previous completion was pending was ignored, leaving the MDEC
  waiting; the previous transfer is now completed first.
- *INI updates (0.3.0)*: saving could corrupt `[section]` headers; fixed and
  covered by a test.

## 4. Not implemented

Logged at run time by `nr_unimplemented` (one warning per feature + count on
exit). None of these was triggered by the game in the tests.

| Component | Feature |
|---|---|
| CD-ROM | `Test` sub-functions beyond the used ones |
| DMA | linked lists outside the GPU channel; directions not supported by the hardware |
| GTE | undefined opcodes |
| CPU | unused COP0/COP2 variants |
| HLE kernel | A/B/C functions not used by the game (each unknown call is logged with its number) |
| Peripherals | SIO1 serial port, parallel/expansion port, neGcon, multitap, light gun |
| CHD | parent (delta) images, versions before 5, zstd codecs (`cdzs`), GD-ROM |
| Asset packs | lower mipmap levels of `Cpag` pages; replacing pictures the game draws itself; OGG files |

## 5. Pending (next steps)

000. **Widescreen bug on the selection screens (2026-12-22): fixed on
   2026-12-28.** The user's recording showed the logo and the arrow next to
   the cars jumping to the right for two pictures every 1.5 seconds. Cause:
   a loop counter of the game was taken for a projected vertex, reached the
   corners (160,0) and (320,0) of the background every 90 vblanks, and that
   triangle was not narrowed with the rest of the menu. These screens are now
   shown at 4:3 like the other menus, and counters are no longer taken for
   vertices ([GRAPHICS.md](GRAPHICS.md#widescreen)). Checked without a window
   on car, cup and track selection, time trial and showdown: no switch to
   16:9 before the race, and 310 pictures of the cup selection equal to the
   ones without PGXP outside the preview box. Original report: on the track selection and vehicle selection screens the picture
   keeps switching between 16:9 and 4:3, to the point of shaking. To see
   it, go to one of those screens and watch it for 30 seconds. Probable
   lead (unconfirmed): these screens mix 2D menus with some 3D (the vehicle
   preview), so the per-vblank 3D/2D decision in `pgxp_sort_frame`
   (`src/psx/gpu.c`) flips; the one-lap run logged switches at vblanks
   4336, 4414, 4439, 4579 and 4965 in the menus.
   Not reproduced on 2026-12-23, with the build of 2026-12-22 that fixed
   the results screen and with the one before it: 30 seconds on each
   screen, and browsing cars (R1, right, down) and tracks, gave one switch
   on entering each screen and none while staying; 12 consecutive window
   captures (Direct3D 12, the user's settings) of each screen show the same
   layout. Both screens counted as 3D (the vehicle preview, 812 projected
   triangles; the track preview, 358): they were shown at 16:9 with the menu
   narrowed. `log_level = 4` logs every switch (`widescreen: vblank N shown
   as ...`).

00. **`--verify-natives` stall (2026-12-22): fixed on 2026-12-23.** The
   trial routines that start or resume in the middle of a function never
   returned to the point where the nested original was expected to end, so
   the whole game ran nested with interrupts off until the CD-ROM read past
   the end of the disc. See [NATIVE.md](NATIVE.md) for the new procedure.
   600 frames of the race from the frame-5000 snapshot with the trials:
   896,337 checks, 0 mismatches, 125,513 calls declined by the natives (the
   original ran them), no stall; the disc tests (verified runs included)
   pass with the same regression images.

0a. **SPU reverb FIR filters: done on 2026-12-23** (deviation D5 removed).

01. **GPU renderers not run in a window for 0.0.5-alpha (2026-12-22):**
   OpenGL and Direct3D 9/10/11/12 were built with GCC and MSVC, but PGXP and
   widescreen were checked only with screenshots of the software renderer.
   Run each GPU renderer in a window with `pgxp = 1` and `widescreen = 1`
   through menus, loading and a race: precise vertices and perspective, HUD
   and billboards narrowed, menus and loading at 4:3 with side bars
   (`nr_video_frame_rect`), no holes at the edges.
   Progress on 2026-12-22 (`claude-features`, while validating FSR 1.0 and
   CAS): every GPU renderer ran the scripted 5,600-frame race in a window
   with both options on. OpenGL and Direct3D 10/11/12 were correct at frames
   5,200 and 5,590 (side bars, HUD and billboards in place). Direct3D 9 drew
   the 3D textures corrupted (noise) with PGXP: Shader Model 3 has no
   `nointerpolation`, so the per-primitive attributes (texture page,
   palette, mode and flags, UV clamp, texture window) were interpolated with
   perspective once PGXP gave the vertices different `w`, and the rounding
   broke the bit extraction of `k_hlsl_sm3`. Fixed the same day: `ps_prim`
   rounds them back to whole numbers. Direct3D 9 with PGXP now matches
   Direct3D 10 (mean difference 0.08/255, the rest from CAS's exact path),
   and without PGXP its picture is unchanged pixel for pixel. Menus on
   2026-12-23: Direct3D 12 with the user's settings on the vehicle and
   track selection screens, and every GPU renderer through the intro and
   title screen (mask bit test), with no fault. The loading screens were
   only passed through.
0. Test Direct3D device loss on real hardware (a crash on Linux writes its
   report: 2027-01-01).
   Plan of 2026-12-22 (the user's decision): full races, championship,
   every track and two players to the end, and the menus and loading
   screens on the GPU renderers, are tested by the user with a test build;
   the comparison with a real console and the platform tests (controllers,
   Windows 7/8/11, device loss) go to beta testers; Linux was tested in
   Docker images (Debian 13, Ubuntu 26.04) on 2027-01-01.
0e. Vulkan renderer (2026-12-28): works on Windows with everything Direct3D 12
   has ([GRAPHICS.md](GRAPHICS.md#vulkan)), and on Linux since 2027-01-01 with
   Mesa's driver that draws with the processor
   ([TESTS.md](TESTS.md#linux)). Open: a real card on Linux; other graphics cards; DLSS on Linux; whole races
   at full speed.
0b. Upscalers: DLSS, FSR 2 and FSR 3 run on Direct3D 12 and Vulkan since 2026-12-28 with
   the library that the player supplies, tested on a GeForce RTX 3060
   ([GRAPHICS.md](GRAPHICS.md#temporal-upscalers-dlss-fsr-2-fsr-3-fsr-4)). Open:
   FSR 4 on a Radeon (built, never run), other cards, whole races at full
   speed, frame generation (not implemented).
0c. Scene effects and the 3D built again (branch `claude-features-v3`,
   2026-12-27): checked on four tracks in short runs (Copper Canyon also with
   two players, menus, pause, results). The faults of the user's recordings of
   replays, prizes and the tornado included, are fixed since 2026-12-30
   (`claude-features-v5`). The other 17 tracks, tunnels and water included, were
   seen in two pictures each on 2027-01-01. Open: whole races
   in a window, the tornado with two players, other graphics cards, Linux, and
   the values of each effect by eye while driving; a hairline crack in the sky
   for one picture may be left (one was seen beside the tornado, not checked
   again after the last change to `nr_pgxp_choose`). DXR (2026-12-28) was tried on a GeForce RTX
   3060 only; Radeon and Arc are open.
0d. Anisotropic filtering: done on 2026-12-27
   ([GRAPHICS.md](GRAPHICS.md#anisotropic-filtering)). (AMD FSR 1.0 and CAS, formerly 0c and part of 0d, work since 2026-12-22:
   see "Validated on the branch `claude-features`".)
1. Walk systematically through every game mode: done on 2026-12-31
   ([Game modes](#game-modes)), with regression references in `nrtests`. Open:
   whole races by a person in a window.
2. Compare with a real console: screenshots, audio and frame timing recorded
   on hardware for the same inputs. (With another emulator: done on 2027-01-01,
   step by step, but for how long things take.)
3. The cars: since 2026-12-28 they run through the instruction-level models
   and can be tested in shorter parts (`engine.physics_parts`), see
   [NATIVE.md](NATIVE.md#the-cars-2026-12-28). Open: whole races by hand with
   short parts, to decide whether they should be the default; and C routines
   written from what the rules do, if the game's own ones ever get in the way
   (181 of their 384 functions run in the scripted race).
4. CPU paused during DMA (D2). Tried on 2026-12-23: halting the CPU one
   cycle per word of every burst or block transfer changed the scripted race
   (the car at 41 mph instead of 39 at frame 5,600, another camera path, a
   camera routine no longer called) and the four regression images. Without
   console measurements of each channel's speed (the CD-ROM's depends on the
   bus delay settings) there is no way to tell which is closer, so it was
   reverted; it needs the beta testers' console recordings first.
5. Test controllers with physical devices (DualShock, DragonRise, PS-to-USB
   adapters, Logitech) on Windows and Linux, by the
   [list](CONTROLLERS.md#the-test-by-hand): all a program can check is checked.
6. Run on real Windows with a graphics card, especially Direct3D 12; build
   with MSVC.
7. Mask bit in the GPU renderers: done on 2026-12-23 (see
   [GRAPHICS.md](GRAPHICS.md)). AMD FSR 1.0 / CAS audited the same day
   (pass order, colour space, noise floor; A/B numbers in GRAPHICS.md).
   Since 2026-12-28 the HUD of a race no longer goes through FSR/CAS or an
   upscaler ([GRAPHICS.md](GRAPHICS.md#the-hud-apart-from-the-3d)).
8. Document the CTRL/SHOC resource types and car/track formats for mods.
   Done on 2026-12-22: texture pages (`Cpag`), the track's centre line and
   mesh (`TCRV`, `TSEG`) and the car roster; on 2026-12-23 `TTEX` (texture
   regions of the mesh) and `TCOL` (a colour table, not collision). On
   2026-12-31 a survey with Ghidra gave the purpose of nearly every resource
   type, the scripts of the tracks, and every identifier of vehicles, tracks,
   narrator, cups, saves and texts ([VEHICLES.md](VEHICLES.md),
   [TRACKS.md](TRACKS.md), [SPEECH.md](SPEECH.md), [TROPHIES.md](TROPHIES.md),
   [SAVES.md](SAVES.md), [TEXTS.md](TEXTS.md)). On 2027-01-01
   every texture ([TEXTURES.md](TEXTURES.md)), `TTXA` included. Still open: `THOR`,
   `TIGR`, `TSUN`, the inside of `Cobj` (so the rays of the 3D audio do not
   see scenery objects yet) and of the sound effect banks.
9. RAM: laps, places, times and prizes of all six racers were found on
   2026-12-31 (`800B12C0`, see [RAM_MAP.md](RAM_MAP.md)). The telemetry, the
   race test and the cheats `p1_lap` and `p2_lap`, which read fixed addresses
   that were another racer's in some races, follow it since the same day.
10. Audio: option D of the audio plan (recreating treble with an AI
   super-resolution model, as an asset pack) was set aside by the user on
   2026-12-22. Ideas left: a measured HRTF for the own engine (Steam Audio
   already uses one; set aside by the user, open for forks: what it takes
   is in [AUDIO.md](AUDIO.md#measured-hrtfs-open-for-forks)), the scenery
   objects (`Cobj`) in the ray scene (the materials of the track faces were
   added on 2026-12-23), shipping `phonon.dll` in packages (its licence
   and notices would have to go with it).
11. **The lost truck (Jay Sauter, number 3) as a vehicle of its own** (asked for by the user on
   2026-12-31, next branch). Today it takes the place of one of the six
   trucks. To have all 57: the roster moved to free memory with everything
   that reads it, the selection screen (where the list turns round, a table of
   56 × 18 bytes with no room after it), the handling (a number above 55 would
   drive like a cup car), the draw of the opponents, and the saves (56 fits in
   its byte, but the original does not know it: a vehicle it knows has to be
   written in its place). Passwords need nothing: the trucks are always open.
   What is known of each is in [VEHICLES.md](VEHICLES.md) and
   [SAVES.md](SAVES.md); why the original may have hidden it,
   [there](VEHICLES.md#why-it-may-be-hidden-h).

### After the first beta: improvements over the original

Start these only after the first beta is available. Each one changes what
the original game does, so keep it optional (off by default) and outside
the golden regression values.

- **Minimap alignment**: the dots follow the car positions, but the outline
  picture does not match their `(3 × position) >> 16` scale everywhere (see
  [the original behaviour](#original-behaviour-reproduced-on-purpose)).
  Draw the dots so that they sit on the outline, for example by projecting
  each position onto the track path first.
