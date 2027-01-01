# RAM map (NASCAR Rumble, SLUS-01068)

Addresses of the game's own data in the console's 2 MB of RAM, used by the
engine for telemetry (F10 in the window, `--telemetry N` in the headless
runner), by the race test and by the named values of cheat files
(`src/app/gamestate.h`). Reading them changes nothing; writing them (cheats)
changes what the game computes.

Every address below marked [V] was checked **on this engine** with the user's disc:
RAM snapshots (`--ram-at`) of the scripted race, compared with the
screenshots of the same frames. The RAM map published by the
[nascar-rumble-modsdk](https://github.com/andreigor17/nascar-rumble-modsdk)
project (found by memory diffing in another emulator) showed where to look;
no file of that project was copied (see the acknowledgements in the README).

Confidence: **[V]** checked here as described; **[H]** not checked.

| Address | Type | Meaning | |
|---|---|---|---|
| `800B6188` | `u32` ×2, every `0x40` bytes | pointer to the car of human player 1 (and player 2 at `800B61C8`); 0 when there is none | [V] |
| car `+0x22` | `u8` | `0x01` / `0x11` for a car the race updates | [V] |
| car `+0xCC` | `u16` | speed shown by the speedometer, in mph | [V] |
| `800B12C0` | `u32` × 6 | the racers **in race order**, first to last: pointers to their records ([below](#cars-in-motion-v)) with laps, place, times and prize | [V] |
| `800AF7CC` | `u32` | how many racers there are | [V] |
| `800AF748` | `u32` | race clock, 1/300 s; the start is at 900. Every step takes it from `800AF738`, which the timer interrupt counts, and keeps the one before in `800AF718`: to move the clock, change the three | [V] |
| `801A2E00`, `801A4204` | `u8` | laps completed by racer 5 and by racer 2 of the grid; **not** always the players' (see the correction below) | [V] |
| `801A4214`, `801A41F6` | `u8` | prize held and place minus 1 of racer 2 of the grid, which is player 1 in the scripted race without a memory card | [V] |
| `800AA5EC` | 56 × 12 bytes | roster of vehicles (also in the executable): [VEHICLES.md](VEHICLES.md#roster-v) | [V] |
| `800B0E40` | `u8`, then 6 × 8 bytes from `800B0E41` | the racers: who drives, vehicle, class, team, level: [VEHICLES.md](VEHICLES.md#racers-of-a-race-v) | [V] |
| `800B7068` to `800B8D17` | record | the player's profile, the part that is saved: [SAVES.md](SAVES.md#the-file-v) | [V] |
| `800B7135` | 36 bytes | progress: classes, locales, cups, vehicles: [TROPHIES.md](TROPHIES.md#progress-v) | [V] |
| `800B7115`, `800B7159` and others | `u8` | kind of race, class, power-ups, laps: [TRACKS.md](TRACKS.md#kinds-of-race-v) | [V] |
| `800AF744` | `u32` | pointer to the variables the scripts of the tracks use (`u32` each): 2 class, 3 players, 5 laps, 19 bonus vehicles found, 22 power-ups, 24 replay | [V] |
| `800B0F40` | 55 × 8 bytes | the narrator's events: [SPEECH.md](SPEECH.md#clips-and-events) | [V] |
| `800AF8C0 + 4 × k` | `u32` | camera of player k: 0 standard, 1 behind, 2 close behind, 3 bumper | [E] |
| `800AB7A0` | text | name of the `.TRK` file of the race ([TRACKS.md](TRACKS.md)) | [V] |
| `800B0528 + 0x24 × k` | 8 bytes | what controller k answered last: 0, type (`41` digital, `73` DualShock), two bytes of buttons (0 = held), right x, right y, left x, left y | [V] |
| `800B04D8 + 0x28 × k` | record | that controller for the game's library: the two bytes at `+0x02` go to its motors (small, large) | [V] |
| `800AF714` | `u32` | fields since the game started; counts on while it loads | [V] |
| `800AF6E0` | `u32` | length of the step being worked out, in 1/300 s | [V] |
| `800AF0E4` | `u32` | seed of the random numbers | [V] |
| racer `+0x2D8` | `s16` | steering as the car gets it, ± the value at `+0x2DA` | [V] |
| racer `+0x338` | `s8` | power-up held, -1 none (3 pushes the car) | [V] |
| car `+0xE0`, then `+0x08` | pointer, `u32` | the driver's record; what they hold, as actions: ✕ `00400000`, ▢ `04000000`, ◯ `01000000`, △ `08000000`, L1 `02000000`, L2 `00100000`, R1 `00800000`, R2 `00200000`, up `40000000`, Select `00040000`, left `10000000`, right `20000000`. `+0x58`: the speedometer, 1 or 2 | [V] |
| `800AF950` | `u32` | record of the menus: `+0` screen, `+2` the one before ([TEXTS.md](TEXTS.md#screens)), `+8` the line the cursor is on | [V] |

**Correction of 2026-12-31: laps, places and prizes of everybody.** Each racer
has a record of `0x6AC` bytes and `800B12C0` lists them in race order. The
fixed addresses this map gave for "player 1" belong to a **place on the grid**:
`801A2E00` to racer 5, `801A41F6` and `801A4214` to racer 2, `801A4204` (given
as player 2's laps) to racer 2 as well. In the scripted race without a memory
card player 1 is racer 2, so place and prize were right, but the lap was not: at
frame 12,600 `801A2E00` holds 1 while the screen shows `lap 1/4`, and the
player's own counter holds 0. With a memory card the player may start
elsewhere (racer 3 in the run checked), and then none of the three is the
player's. The mistake was this map's and the engine's, not the game's: the
game itself always goes through the pointers. The way that always works, and
the one the telemetry, the race test and the cheats `p1_lap` and `p2_lap` use
since 2026-12-31 (`nr_gamestate_racer`): take the player's race object from
`800B6188` (`800B61C8` for player 2) and look for the record in `800B12C0`
whose first word is that address.

### Race objects (cars) [V]

The cars are records of `0xFC` bytes. `800B5B00` holds how many race objects
there are (25 to 42 seen; at most 192) and `800B5B08` their addresses. Where
they lie differs from track to track: until 2026-12-27 this map gave the
fixed start `800C0860`, which holds for Copper Canyon only, so the scene
effects and the 3D sound did not find the cars elsewhere. The player pointers
above point to two of them.

| Offset | Type | Meaning |
|---|---|---|
| `+0x00`, `+0x04` | `u32` | previous / next record (a linked list) |
| `+0x08` | `u32` | update routine (one for the computer's cars, one for the human's) |
| `+0x0C` | `u32` | object id (`0x14`..`0x19` for the six cars of a race); sound emitters name their owner by it |
| `+0x22` | `u8` | `0x01` human, `0x11` computer; other values for other objects |
| `+0x24` | `u8` | racer index, 0 = player 1 |
| `+0x34` | 3 × 3 `s32` | orientation, 1.0 = `0x10000` |
| `+0x58` | 3 × `s32` | position (x, y, z; **y up**) |
| `+0x64` | 3 × `s32` | position a moment earlier |
| `+0xCC` | `u16` | speed shown by the speedometer (mph) |

Scale: about **675 world units per metre** (distance travelled against the
speedometer over 189 samples of the scripted race, spread ±5 %; the track
centre-line points of `Ctrk` × 32 are the same units).

### Cars in motion [V]

`800B12C0` holds pointers to one more record per racing car, `800AF7CC` how
many there are. Found on 2026-12-28 by reading them at every step of a race
and by writing speed and direction (the car went where it was sent).

| Offset | Type | Meaning |
|---|---|---|
| `+0x000` | `u32` | the car's race object (above) |
| `+0x148` | 3 × `s32` | spin around the car's axes |
| `+0x154` | 3 × `s32` | speed along the car's axes: right, up, forward; 256 per mph |
| `+0x160` | 3 × `s32` | the slope of the ground under the car (its normal, 1.0 = `0x10000`) |
| `+0x16C` | 3 × `s32` | where the car was before the last part of the step |
| `+0x180` | `u8` | bit 0 the body touched a wall, bit 1 the ground or another car |
| `+0x18C` | 3 × `s32` | speed along the world's axes |
| `+0x1A0` | `s32` | how high the car may be above the ground, world units |
| `+0x318` | `s16` | point of the track's centre line the car is at |
| `+0x31A`, `+0x31B` | `u8` | place in the race minus 1, and the one before |
| `+0x31C`, `+0x320` | `u32` | how long it has had this place, and had the one before (1/300 s) |
| `+0x324` | `s32` | points of the centre line driven in this lap; when they reach the number of points of the track the lap is complete (routine at `8003014C`) |
| `+0x328` | `u32` | laps completed: 0 on the first lap |
| `+0x32C` | `u32` | race clock when this lap began |
| `+0x330` | `u32` | race clock at the finish minus 900; 0 while racing |
| `+0x334` | `u32` | best lap, 1/300 s |
| `+0x338` | `s8` | power-up held, −1 none: numbers and names in [SPEECH.md](SPEECH.md#events) |
| `+0x33A` | `u16` | effects on the car, one bit per power-up number |

The race object's `+0x10` and `+0x11` are the stretch and the face of the track
under the car (`0xFF`: none), `+0x12` its place along the track and `+0x7C` the
height of the ground (16 units).

### Cameras [V]

| Address | Type | Meaning |
|---|---|---|
| `800B617C + 0x40 × k` | 3 × `s32` | camera position of player k (k = 0, 1) |
| `800AF570`, `800AF6D4` | `u32` | pointers to the view records; in a two-player race each points to one player's view most of the time, but `800AF6D4` points to player 1's view while it is drawn, so the record nearest to the player's camera is taken (same position while driving; after the crash of the scripted race it was 0.4 m away) |
| view `+0x04` | `s16` | minus the yaw, 4096 per turn |
| view `+0x0C` | 3 × 3 `s32` | orientation, 1.0 = `0x10000`; its columns are the camera's right, up and forward directions in world coordinates |
| view `+0x60` | 3 × `s32` | camera position (equal to the one above) |

**Replays.** When a replay changes to another camera, the view record moves
first and the picture is drawn from it; the position of player k's camera
(`800B617C`) follows one picture later. Until 2026-12-30 such a picture had no
known camera, and the scene effects left it out. `nr_gamestate_drawn_view`
finds the record by the rotation the game loads.

How it was checked: a diagnostic of this engine (`--gte-log`) logged every
perspective transform of race frames. The world is drawn with one rotation
and no translation (the vertices are made relative to the camera rounded to
16 units); that rotation equals the view matrix above (transposed, with the
screen's y axis down), and the player's car lies on its forward axis
(0.5 units off centre at 4,250 units away) while the camera follows it. The
forward direction read by `nr_gamestate_camera` equals the drawn rotation's
at seven frames of the scripted race, crash included (to the 3 decimals of
the log).

### Track, models and visibility [V]

| Address | Meaning |
|---|---|
| `800AF8D8` | pointer to the record of the track |
| `800AF56C` | pointer to the work area with the list of models drawn (`+0x984`) |
| `800B62A0 + 0xBC × k` | one byte per stretch of track for player k: 0 = not drawn, bits 0–1 = texture size; `+0xB8`, `+0xB9` first stretch and how many are considered |

Their layout is in [FORMATS.md](FORMATS.md#in-memory-the-track-and-the-models-v).
Speed, lap and position of the telemetry were read on four tracks and match
the screen.

### Scales and light of the 3D [V]

Not in RAM but in the GTE registers the game loads; the scene effects read
them (`src/app/scene_track.c`):

- the scenery is drawn with no translation, its vertices relative to the
  camera and divided by 16 (the camera rounded down to 16 units); cars near
  the camera at full size, distant cars at 1/2, their shadows at 1/16;
- puffs of smoke and fire: one point each, divided by 16 like the scenery, at
  `8003C19C` (some emitters load a rotation before it, so the numbers alone do
  not tell them from a car);
- the funnel of the tornado is a model (42 vertices, 36 faces, 28 m, no
  normals) that is not turned and drawn at 1/2: its transform has the rotation
  of the scenery, but not its scale. Its picture moves from field to field; it
  adds light by night (blend mode 1) and takes light by day (mode 2);
- the backdrop (sky dome, mountains) is drawn first and follows the camera at
  a fraction of its movement (7/8 and 15/16);
- row 1 of the light matrix is the direction of the sun in the car's own
  axes. Turned back to the world it was (-0.40, 0.56, 0.72) for every car on
  Copper Canyon: one sun per track.

### Sound [V]

| Address | Type | Meaning |
|---|---|---|
| `800B4DB0 + 0x38 × v` | record | the game's state for SPU voice v (`+0x14` = v, `+0x04` and `+0x05` volume, `+0x06` pan, 0x00 left to 0x7F right, `+0x10` sound number, `+0x20` base pitch, `+0x24` emitter pointer, 0 when the sound has no place: music, speech, menus, the player's own engine) |
| emitter `+0x00` | `s32` | id of the object that makes the sound (`+0x0C` of a car), -1 none |
| emitter `+0x14`, `+0x18` | `s32` | x and z of the sound: the game's sound is flat (it pans by the angle around the listener) |
| `800B0A2C + 0x1C × v` | record | the game's copy of voice v: sample, state, voice, pitch, left and right volume |
| `800B3B10 + 0x20 × k` | 3 × `s32` | the game's listener position for player k (up to 2.4 m from the camera while driving) |

Checked on 660 sounding voices of the scripted race: the record number
always matches the voice, and for all 217 placed voices with a clear pan the
side of the game's left/right volumes matches the side of the emitter seen
from the camera. The 3D audio (`docs/AUDIO.md`) uses these addresses.

**Two players.** The game plays every placed sound twice, once per player:
the record with pan 0x00 is what player 1 hears, the one with 0x7F what player
2 hears, and its volume follows the distance to that player's camera. Checked
on 2026-12-28 at 20 moments of a two-player race (frames 5,310 to 6,260): no
other pan value, all 131 sounding voices on the matching side of the SPU, and
in 48 pairs of different volume the louder one belonged to the nearer player
every time. Player 2's view record was reachable through the two view pointers
at 9 of the 20 moments; at the others the direction from the camera to the
player's car is used, which had the same yaw wherever both were known.

The race position of player 1 in a single-player race is the byte at
`801A41F6` plus 1 (found on 2026-12-23): over 42 snapshots of the scripted
one-lap race (every 200 frames from 5,000 to 13,200) it followed the screen
exactly (`3/6`, `3/6`, `5/6`, `5/6`, then `6/6`), and it held 5 for the
whole 4-lap scripted race, where the screen shows `6/6` from frame 6,000 to
17,000; it is the only byte of the 2 MB that does so. The telemetry shows
it (`pos 4` at frame 5,600 of the race test, where the screen shows `4/6`;
the race test checks it). In a two-player race
it does **not** follow the screen (1, 2, 3 while player 1 shows `5/6`), and
`801A2E00 + 0x1404` there holds pointers, not player 2's block: the
two-player layout is different.

Not found: the race position of player 2 and of the computer's cars, and
the computer's lap counters. Searched on 2026-12-23 in 58 snapshots of the
4-lap race (every 200 frames, 5,600 to 17,000): no group of 6 bytes, at
any stride up to 0x400 bytes (and 0x1404), is an ordering of 0..5 or 1..6
in every snapshot; no group of 6 pointers (stride up to 0x100 bytes) to
the six car records is; no group of 5 or 6 bytes at a stride up to 0x2000
behaves like lap counters (same start, never decreasing, at least three
going up at different times). The game may keep the computer's progress as
a distance along the track and work out positions when it draws them.

**Found on 2026-12-31** by reading the routine that sorts the racers
(`8002FC9C`): all of it is in the records that `800B12C0` lists in race order
(table above). Checked at nine moments of the 4-lap race and one of a
two-player race: order, place and lap of both players matched the screen (`5/6`
and `6/6` with two players), and the laps of the computer's cars went up one by
one. The search could not find them because one of the six records lies apart
from the other five, so no regular stride reaches them all.

How they were checked (2026-12-22, scripted single race, frames 5,590 to
16,000):

- the pointer at `800B6188` held `800C0A58` during the race with the user's
  memory card, and `800C0B54` without a memory card (the car chosen by
  default is another one): the car structure is not at a fixed address;
  the byte at `+0x22` was `0x01`;
- `+0xCC` read 105 at frame 5,590 while the speedometer showed 104 (it is
  drawn one frame later) and followed the race (26 to 160 mph); without a
  memory card the car hits a wall near frame 5,500 and the speedometer shows
  38 mph at frame 5,599 while the RAM holds 39 at frame 5,600 (the race test
  checks this value);
- `801A2E00` went 0 → 1 → 2 as the HUD went from lap 1 to lap 3
  (frames 9,000 → 10,000 and 15,000 → 16,000), with a memory card; without one
  it is the counter of another racer (correction above);
- the fixed speed addresses of the other project (`800B2D64`, `800C0A28`)
  do **not** hold the speed in this race: the car structure moves between
  races, which is why the engine follows the pointer.

Checked again on 2026-12-28, and by the race test on 2026-12-30, at frame 5,600 without a memory
card: car at `800C0B54`, 39 mph, first lap, race position 4, six cars with one
human, camera at 169886, 35393, 683449, 6 voices placed.

## Cheat names

`mods/<name>/cheats.txt` accepts `name = value` for these (see
[MODS.md](MODS.md#cheats)):

| Name | Effect |
|---|---|
| `p1_lap = N`, `p2_lap = N` | keeps player 1's / 2's lap counter at lap N (1 = first lap) every frame, wherever the player started |
