# Tracks

Every identifier the game uses for its 21 race tracks: locale and track
numbers, files, menu texts, records, and the small scripts that make each
track speak, hide a vehicle or start something. When each one opens is in
[TROPHIES.md](TROPHIES.md).

Found on 2026-12-31 with Ghidra on the user's executable and in the
resources of all 21 `.TRK` files, and compared with this engine's RAM.
Confidence, as in [FORMATS.md](FORMATS.md): **[V]** seen on the running
game, **[E]** read in the executable or in every file concerned, **[H]**
not confirmed.

## Two numbers: locale and track **[V]**

A track is a pair: the **locale** (0 to 6) and the **track** inside it (0 to
2). A table at `800ABDD4` has 16 bytes per locale: a pointer to the
two-letter code of the folder and three pointers to the names of the `.TRK`
files.

| Locale | Code | Folder | Name | Text id | Record |
|---|---|---|---|---|---|
| 0 | `GR` | `CW/LOCGR` | Gold Rush | 5000 | `800ABDD4` |
| 1 | `MC` | `CW/LOCMC` | Metropolis | 5010 | `800ABDE4` |
| 2 | `SE` | `CW/LOCSE` | Southern Exposure | 5020 | `800ABDF4` |
| 3 | `BB` | `CW/LOCBB` | Beach Blast | 5030 | `800ABE04` |
| 4 | `BL` | `CW/LOCBL` | Bad Lands | 5040 | `800ABE14` |
| 5 | `MG` | `CW/LOCMG` | Mardi Gras | 5050 | `800ABE24` |
| 6 | `JT` | `CW/LOCJT` | Bonus | 5060 | `800ABE34` |

Two more rows follow for the menus, without files: 7 (`WC`, text 5070, Wild
Card Cup) and 8 (`EA`, text 5080, EA Cup). They are cups, not places
([TROPHIES.md](TROPHIES.md#cups)).

| Locale | Track | File | Name | Text id | Preview | Records | Centre line | Hidden vehicle |
|---|---|---|---|---|---|---|---|---|
| 0 | 0 | `GR1` | Copper Canyon | 5001 | 1000 | `800B7198` | 727 | — |
| 0 | 1 | `GR2` | Golden Rule | 5002 | 1001 | `800B71F8` | 1024 | Loader |
| 0 | 2 | `GR3` | Silver Falls | 5003 | 1002 | `800B7258` | 1048 | — |
| 1 | 0 | `MC1` | Night Flight | 5011 | 1003 | `800B72B8` | 940 | Hot Rod |
| 1 | 1 | `MC2` | Urban Decay | 5012 | 1004 | `800B7318` | 1073 | — |
| 1 | 2 | `MC3` | Ship Shape | 5013 | 1005 | `800B7378` | 1023 | Tow Truck |
| 2 | 0 | `SE1` | Fowl Play | 5021 | 1006 | `800B73D8` | 932 | Chicken Truck |
| 2 | 1 | `SE2` | Crawdad Crossing | 5022 | 1007 | `800B7438` | 920 | — |
| 2 | 2 | `SE3` | Hog Hollow | 5023 | 1008 | `800B7498` | 869 | Road Captain |
| 3 | 0 | `BB1` | Blast Off | 5031 | 1009 | `800B74F8` | 970 | — |
| 3 | 1 | `BB2` | Rip Tide | 5032 | 1010 | `800B7558` | 971 | RV |
| 3 | 2 | `BB3` | Dog Tired | 5033 | 1011 | `800B75B8` | 778 | Sprint |
| 4 | 0 | `BL1` | Stoney Creek | 5041 | 1012 | `800B7618` | 552 | Jet Car |
| 4 | 1 | `BL2` | High Noon | 5042 | 1013 | `800B7678` | 776 | — |
| 4 | 2 | `BL3` | Kirk Rock | 5043 | 1014 | `800B76D8` | 902 | — |
| 5 | 0 | `MG1` | Rajin Cajun | 5051 | 1015 | `800B7738` | 986 | — |
| 5 | 1 | `MG2` | Big Easy | 5052 | 1016 | `800B7798` | 855 | Golf Cart |
| 5 | 2 | `MG3` | Swamp Romp | 5053 | 1017 | `800B77F8` | 893 | — |
| 6 | 0 | `JT1` | Velodrome | 5061 | 1018 | `800B7858` | 553 | — |
| 6 | 1 | `JT2` | Road to Ruin | 5062 | 1019 | `800B78B8` | 946 | — |
| 6 | 2 | `JT3` | Circus Minimus | 5063 | 1020 | `800B7918` | 114 | — |

- **File**: `CW/LOC<code>/<code><track + 1>.TRK`; the music and the narrator
  of the three tracks of a locale are in one file, `<code>.AV`
  ([SPEECH.md](SPEECH.md)).
- **Text id**: `5000 + 10 × locale + track + 1` ([TEXTS.md](TEXTS.md)).
- **Preview**: resource `TkFE` of `CW/FEND/FE.TRK`, the small model that turns
  on the screen of a new track: `1000 + 3 × locale + track`.
- **Pictures** of the selection screen, also in `FE.TRK`: `Lmdc`
  `4 × locale` for the locale, `Tmdc` `4 × locale + track + 1` for the track,
  counted in the order of the file: the ids are others
  ([TEXTURES.md](TEXTURES.md#places-lmdc-and-tmdc)).
- **Records**: address of the track's six records in RAM
  ([SAVES.md](SAVES.md#track-records)).
- **Centre line**: points of `TCRV` ([FORMATS.md](FORMATS.md)); the game counts
  the distance driven in these points.
- **Loading screens**: three per track, `<code><track + 1>A.LSC`, `B` and `C`;
  the letter comes from the frame counter modulo 3. The first race with the
  default controls shows `HELP1.LSC` or `HELP2.LSC` instead (one per kind of
  controller); the way back to the menus `CW/FEND/FELD.LSC`.

### In RAM

| Address | Type | Meaning | |
|---|---|---|---|
| `800AF386` | `s16` | locale loaded or about to be | [V] |
| `800AB7A0` | text | name of the `.TRK` file loaded; the engine takes the track from here. Which file the drive reads does not tell: after the music of a race it reads on into the `.TRK` files that follow on the disc | [V] |
| `800B7194`, `800B7195` | `u8` | locale and track chosen in the menu (saved) | [V] |
| `800B7169`, `800B716A` | `u8` | locale and track of the current race of a championship | [E] |
| `800B716B`, `800B716C` | `u8` | races of the championship, and how many have started | [V] |
| `800B716D`, `800B7173` | 6 × `u8` | locales and tracks of its races | [E] |

## Kinds of race **[V]**

`800B7115` holds the kind. All fifteen were started from the menus on
2026-12-31 and the byte read:

| Value | Players | Race |
|---|---|---|
| 0, 1 | 1 | single race: standard, with a Cyber Driver as team mate |
| 2, 3, 4 | 1 | championship: standard, with a Cyber Driver, against a Legend |
| 5 | 1 | time trial |
| 6 | 1 | showdown (one opponent, one lap) |
| 7, 8, 9 | 2 | single race: standard, both in one team, each with a Cyber Driver |
| 10, 11, 12 | 2 | championship: the same three |
| 13 | 2 | time trial |
| 14 | 2 | showdown |

| Address | Type | Meaning | |
|---|---|---|---|
| `800B7114` | `u8` | human players | [V] |
| `800B7159` | `u8` | racing class: 0 Kid Play, 1 Rookie, 2 Pro, 3 Elite | [V] |
| `800B715A` | `u8` | power-ups: 0 none to 3 the most | [V] |
| `800B7116` | `u8` | laps of this race: 1 in a showdown, 4 in championships and time trials, else what Race Options says (1 to 8) | [V] |
| `800B7167` | `u8` | 1 when teams race | [V] |
| `800B7168` | `u8` | 0 no championship, 1 cup of a locale, 2 Wild Card Cup, 3 EA Cup | [E] |

## Scripts of a track **[E]**

Each `.TRK` carries small programs for its actors: the things beside and on
the road (`Cact`) and what produces more of them (`Csac`). They are in a
stack language of one-byte operations, run by the routine at `80067890`.

**Where they are.**

- Resource `RPNS`: all shared scripts of the track, one after the other, each
  closed by a zero byte.
- Header (`SHDR`) of an actor: `+0x24`, `+0x28` and `+0x2C` are offsets in
  `RPNS`: what to run when it is touched, when it goes away and when it is
  switched on. `+0x30` and `+0x34` are the lengths of two scripts of its own
  that start at `+0x38`: a condition, and what to do when it holds. An actor
  whose condition gives 0 while the track loads is not there at all.

**The language.** Values go on a stack; an operation takes its operands from
there.

| Bytes | Meaning |
|---|---|
| `80` to `FF` | the value 0 to 127 |
| `01 n`, `02 n`, `03 h l`, `04` + 4 | the values −1 − n, 128 + n, a 16-bit and a 32-bit number |
| `05` | who caused it (the number of an actor or a racer) |
| `08 n`, `14 n` | jump over n − 1 bytes: always, only if the value is 0 |
| `09`, `21` to `26`, `2C`, `2D` | not; =, ≠, >, ≥, <, ≤ (the lower value against the upper one); and, or |
| `27` to `2B` | + − × ÷ remainder |
| `0B` | a random number below n (n negative), or one of 32 drawn when the race starts |
| `10`, `13`, `12` | read the game's variable n, the track's variable n (100 of them), the timer n (in 1/60 s, counting down) |
| `15` to `20`, `30` to `37` | add 1, subtract 1, set, add to, subtract from those three |
| `0C`, `0D` | the narrator says clip n: when he is free, or at once |
| `0E`, `0F` | sound of clip n from the place of the actor: when nothing speaks, or at once |
| `2F` | ask an actor something; with actor −1: is bonus vehicle n already found |
| `38`, `39`, `3A` | send a message to one actor, to a group, to a family |
| `3B` | open or close a stretch of the paths of the computer's cars |
| `3C`, `3D` | start a producer of actors (`Csac`), or a group of them |

Variables of the game (`800AF744` points to them, `u32` each): 2 racing class,
3 human players, 5 laps, 19 bonus vehicles found (one bit each), 22 power-ups,
24 replay.

A pattern that comes back on most tracks: if timer 0 has run out, set it to
360 (six seconds) and play a sound at the place. What each script says is in
[SPEECH.md](SPEECH.md#what-the-tracks-say).

### The nine hidden vehicles

One actor on nine tracks is a bonus vehicle to pick up. Its type is 6, but other
things are of that type too: only its number (in the table) tells it. Its
condition reads: not found yet, **and** the racing class is at least the one
below. When the player drives through it, its script sets the bit and makes
the narrator speak (event 5).

| Track | Vehicle | Roster id | Bit | Actor | From class |
|---|---|---|---|---|---|
| `GR2` Golden Rule | Loader | 47 | 0 | `Cact` 29 | Rookie |
| `BB3` Dog Tired | Sprint | 48 | 1 | `Cact` 56 | Rookie |
| `BL1` Stoney Creek | Jet Car | 49 | 2 | `Cact` 42 | Pro |
| `MC3` Ship Shape | Tow Truck | 50 | 3 | `Cact` 48 | Rookie |
| `SE1` Fowl Play | Chicken Truck | 51 | 4 | `Cact` 13 | Rookie |
| `BB2` Rip Tide | RV | 52 | 5 | `Cact` 14 | Rookie |
| `MG2` Big Easy | Golf Cart | 53 | 6 | `Cact` 13 | Pro |
| `MC1` Night Flight | Hot Rod | 54 | 7 | `Cact` 74 | Pro |
| `SE3` Hog Hollow | Road Captain | 55 | 8 | `Csac` 57 | Pro |

Checked on Golden Rule on 2026-12-31 **[V]**: without a memory card actor 29
is in the list of actors; with a test save in which only the Loader was
found, variable 19 read 1 and the actor was not there. A save with all ten
bonus vehicles gave `3FFh` (bit 9 is the EA Sports Car, which no track hides).

All nine were picked up on the running game on 2027-01-01 **[V]**, by driving
through each of them in a race of its class: the bit is set at once, the vehicle
comes after the results, the next race on that track has it no more, and a
console switched on again finds all nine on the memory card. The Road Captain
is not there when the race starts: it comes out when actor 79, which hides it,
is broken. `nrtests` repeats this on every run with the disc
([TESTS.md](TESTS.md#with-the-users-data-nr_disc), run `hidden`).

The bits become vehicles of the player when the race is over and its results
are worked out ([TROPHIES.md](TROPHIES.md#bonus-vehicles)).

## Actors

The list of actors in RAM starts at `800AF87C` (each points to the next with
its first word); `+0x1C` is the actor's number in the `.TRK`, `+0x22` its
type: 1 and 17 the vehicles, 6 the hidden vehicle and other things to run over, 11, 14 and 22 others.
Racers are numbered from 1000. The race objects of
[RAM_MAP.md](RAM_MAP.md#race-objects-cars-v) are the same records **[V]**.
