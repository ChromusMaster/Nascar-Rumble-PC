# The narrator's lines

Every spoken line of the race narrator, by the number the game uses: the
**event** that asks for it, the **clip** it plays in each locale, what makes it
happen and how often it may.

Found on 2026-12-31 with Ghidra on the user's executable, in the `Ctos` table
and the scripts of all 21 tracks and in the seven `.AV` files. The table of
events was compared with this engine's RAM in five races on four locales, and
one line was followed from the event to the sound. Confidence, as in
[FORMATS.md](FORMATS.md): **[V]** seen on the running game, **[E]** read in the
executable or in every file concerned, **[H]** not confirmed.

The lines themselves are not here: they are the game's recordings and words
([LEGAL.md](LEGAL.md)). A clip is identified by its name on the disc, its
number and its length. To hear one from your own copy:
`nrtool swvr-wav IMAGE CW/LOCGR/GR.AV OUT.wav`; to replace one with a recording
of yours: `audio/GR.AV/<name>.wav` in an [asset pack](MODS.md#asset-packs).

## Clips and events

- Each locale has one `.AV` file with 284 to 301 clips and, at the end, the
  music of its tracks. The three tracks share it.
- The **clip number** is the place in that file. The same line has another
  number in another locale, and not every locale has every line: 498 different
  clips fill 2,053 places.
- The **event number** (0 to 54) says what the clip is for and is the same
  everywhere.
- The resource `Ctos` 1 of each `.TRK` joins them **[E]**: `u32` magic
  (`SOTt`), size, 1, number of clips, then 12 bytes per clip: offset in the
  `.AV`, bytes reserved (`6000h` or `C000h`), event.
- The names are the last eight characters of what the recording was called
  when the disc was made, followed by `.stream`.

When a track loads, the game builds a table at `800B0F40`, 55 events of four
`s16` **[V]**:

| Offset | Meaning |
|---|---|
| `+0` | first clip of the event |
| `+2` | how many it has |
| `+4` | which one was said last (counted from the first; −1 none) |
| `+6` | when, in units of 256/300 s |

Speech plays at SPU pitch `0400h`, **11,025 Hz** **[V]**: clip 279 of `GR.AV`
(10,048 bytes) sounded for 95 fields on voice 8, as that rate gives.

## How a line is chosen **[E]**

1. The event asks the routine at `8002B920` with a waiting time.
2. If the same event spoke less than *waiting time × factor* ago, nothing
   happens. The factor depends on the racing class: 2 in Kid Play, 2.5 in
   Rookie, 3 in Pro, 4 in Elite (`80010DE0`). The higher the class, the more
   silent the narrator.
3. One of the event's clips is drawn at random, but never the one said last.
4. The line goes to a queue of eight (`800B1160` count, `800B1162` next,
   entries of 12 bytes from `800B1164`: clip, kind, owner). Most events are
   dropped when something is already waiting or sounding; places gained and
   lost, the finish and the scripts of the tracks wait their turn.
5. Nothing is said while the game is paused, after the end of the race and
   with the voice volume at 0. `800AF780` holds the clip being said **[V]**.

## Events

Waiting time in seconds in Rookie (table value × 256/300 × 2.5). "—" = no
limit.

| Event | When | Asked at | Waits |
|---|---|---|---|
| 0 | not the narrator: animals, machines, crowds, water, played from their place on the track by its scripts | scripts | — |
| 2 | the player's vehicle flies fast through the air | `800524B4` | 32 s |
| 3 | the player lost a place, held for over 3 s before, and has been in the new one for 1 to 3 s | `8002FC9C` | 21 s |
| 4 | contact with another vehicle | `8005C05C` | 21 s |
| 5 | a hidden bonus vehicle was found ([TRACKS.md](TRACKS.md#the-nine-hidden-vehicles)) | scripts | — |
| 6 | the player has led for more than 5 s | `8002FC9C` | 38 s |
| 7 | finished first | `8003014C` | — |
| 8 | finished neither first nor last | `8003014C` | — |
| 9 | finished last | `8003014C` | — |
| 11 | the player used the button that puts the vehicle back on the road | `8004CAE8` | 11 s |
| 12 | Kid Play only: the same place for 30 s; encouragement | `8002FC9C` | 26 s (Kid Play) |
| 14 | the player has been last for more than 5 s | `8002FC9C` | 38 s |
| 15 | the last lap begins (races of more than one lap) | `8003014C` | — |
| 16 | a power-up was picked up | `800319C4` | 9 s |
| 17 | meant for hitting the same thing twice, but never said: the call at `8005C974` needs one of the two vehicles to be missing, which was ruled out before, and the note of what was hit last is always 0 | nobody | |
| 18 to 25 | the player uses power-up 0 to 7 (below) | `8002EC00` | 11 s |
| 26 | the Joker, by its number (18 + 8); no routine asks for it | nobody | |
| 29 | the player runs over a gas can (29 + 0) | `8002F268` | 11 s |
| 30 | the player is frozen (29 + 1) | `8002F268` | 11 s |
| 33 | the player slips on oil (29 + 4) | `8002F268` | 11 s |
| 34 | a storm over the player (29 + 5) | `8002F268` | 11 s |
| 36 | a twister lifts the player (29 + 7) | `8002F268` | 11 s |
| 39 | something to see or to smell beside the road, on any locale | scripts | — |
| 42 | a hard crash: for one, more than 48 mph lost at once | `80054A14`, `80055F44`, `8005C05C` | 26 s |
| 43 | the player gained a place (as event 3) | `8002FC9C` | 21 s |
| 44 | the wrong way for more than 1 s | `800429D0` | 17 s |
| 48 | the scenery of Beach Blast | scripts | — |
| 49 | the scenery of Bad Lands | scripts | — |
| 50 | the scenery of Gold Rush | scripts | — |
| 51 | the scenery of Metropolis | scripts | — |
| 52 | the scenery of Mardi Gras | scripts | — |
| 53 | the scenery of Southern Exposure (on Beach Blast one clip has this number: seagulls) | scripts | — |

**Event 17 in NR Engine.** `game.lost_lines = 1` (launcher: Advanced,
"Narrator's lost lines") makes the narrator say these six lines: when a car the
player was in contact with hits again, 0.3 to 8 seconds after they parted, with
the waiting time the game's own call asks for (21 s in Rookie) **[V]**. The
engine keeps the note of who hit whom that the game never writes. The game's
random numbers are not used for it, so a race runs the same.

Events 1, 10, 13, 27, 28, 31, 32, 35, 37, 38, 40, 41, 45, 46, 47 and 54 have no
clip on any locale. Some would be 29 + n for power-ups that cannot hit the
player.

**Power-up numbers**, used in 18 + n and 29 + n, and in the byte at `+0x338` of
a racer ([RAM_MAP.md](RAM_MAP.md#cars-in-motion-v)):

| n | Power-up | Lasts | n | Power-up | Lasts |
|---|---|---|---|---|---|
| 0 | Bad Gas | 6 s | 6 | Super Traction | 14 s |
| 1 | Freeze | 5 s | 7 | Twister | 1.7 s |
| 2 | Invincible | 10 s | 8 | Joker (another one, at random, when used) | lost after 10 s |
| 3 | Nitro | 6 s | 9 | Big Rumble | 12 s |
| 4 | Oil Slick | 7 s | 10 | Shockwave | 1 s |
| 5 | Storm | 9 s | | | |

(`800AA90C`, 4 bytes each, first `u16` in 1/300 s: how long the effect lasts,
on the player who uses it or on the one it hits.) Big Rumble and Shockwave
would be events 27 and 28, which have no clips: they are never spoken of.

### Clips of each event

First clip + number of clips. Event 0 excepted, the clips of an event follow
one another.

| Event | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|
| 0 | 2 apart | 5 apart | 10 apart | 5 apart | 5 apart | 6 apart | 4 apart |
| 2 | 0+10 | 0+10 | 0+10 | 0+10 | 0+10 | 0+10 | 0+10 |
| 3 | 10+15 | 10+15 | 13+15 | 16+15 | 22+15 | 11+13 | 10+13 |
| 4 | 26+13 | 26+15 | 28+14 | 31+15 | 37+15 | 25+15 | 23+15 |
| 5 | 39+3 | 42+4 | 44+4 | 47+4 | 53+4 | 42+4 | 39+3 |
| 6 | 42+8 | 47+10 | 48+10 | 51+10 | 57+10 | 46+10 | 42+10 |
| 7 | 50+7 | 57+7 | 58+7 | 61+7 | 67+7 | 56+7 | 52+7 |
| 8 | 57+6 | 64+6 | 65+6 | 68+6 | 74+6 | 63+6 | 59+6 |
| 9 | 63+7 | 70+7 | 71+7 | 74+7 | 80+7 | 69+7 | 65+7 |
| 11 | 80+4 | 77+4 | 78+4 | 82+4 | 87+4 | 77+4 | 72+4 |
| 12 | 84+15 | 81+15 | 82+15 | 87+15 | 91+15 | 81+15 | 76+15 |
| 14 | 99+9 | 96+10 | 97+7 | 102+10 | 106+10 | 96+10 | 91+10 |
| 15 | 108+10 | 110+10 | 104+10 | 112+10 | 116+10 | 109+10 | 102+10 |
| 16 | 118+19 | 120+19 | 114+19 | 123+19 | 126+19 | 119+19 | 112+19 |
| 17 | 137+6 | 139+6 | 133+6 | 142+6 | 145+6 | 138+6 | 132+6 |
| 18 | 143+7 | 145+7 | 139+7 | 148+7 | 151+7 | 144+7 | 138+7 |
| 19 | 158+9 | 160+9 | 154+9 | 163+9 | 166+9 | 159+9 | 153+9 |
| 20 | 167+8 | 169+8 | 163+8 | 172+8 | 175+8 | 168+8 | 162+8 |
| 21 | 179+8 | 181+8 | 175+8 | 184+8 | 187+8 | 180+8 | 174+8 |
| 22 | 187+4 | 189+4 | 183+3 | 192+4 | 195+3 | 188+4 | 182+4 |
| 23 | 150+8 | 152+8 | 146+8 | 155+8 | 158+8 | 151+8 | 145+8 |
| 24 | 191+5 | 193+5 | 186+5 | 196+5 | 198+5 | 192+5 | 186+5 |
| 25 | 196+6 | 198+6 | 191+6 | 201+6 | 203+6 | 197+5 | 191+6 |
| 26 | 175+4 | 177+4 | 171+4 | 180+4 | 183+4 | 176+4 | 170+4 |
| 29 | 202+4 | 205+4 | 199+4 | 207+4 | 210+4 | 203+4 | 197+4 |
| 30 | 213+8 | 216+8 | 210+8 | 218+8 | 221+8 | 214+8 | 208+8 |
| 33 | 221+7 | 224+7 | 218+7 | 226+7 | 229+7 | 222+7 | 216+7 |
| 34 | 206+7 | 209+7 | 203+7 | 211+7 | 214+7 | 207+7 | 201+7 |
| 36 | 228+8 | 231+8 | 225+8 | 233+8 | 236+8 | 229+8 | 223+8 |
| 39 | 236+16 | 240+16 | 239+16 | 242+16 | 244+16 | 237+16 | 231+16 |
| 42 | 252+14 | 256+15 | 257+14 | 259+15 | 262+15 | 253+15 | 248+15 |
| 43 | 266+13 | 271+15 | 271+15 | 274+15 | 277+15 | 268+15 | 263+12 |
| 44 | 279+9 | 286+9 | 286+9 | 289+9 | 292+9 | 283+9 | 275+9 |
| 48 | — | — | — | 10+6 | — | — | — |
| 49 | — | — | — | — | 11+11 | — | — |
| 50 | 70+9 | — | — | — | — | — | — |
| 51 | — | 106+4 | — | — | — | — | — |
| 52 | — | — | — | — | — | 106+3 | — |
| 53 | — | — | 234+5 | 241+1 | — | — | — |

## What the tracks say

Remarks and placed sounds of the scripts of each track
([TRACKS.md](TRACKS.md#scripts-of-a-track-e)): clip number, name and (event).

| Track | Remarks (`0C`) | Placed sounds (`0E`) |
|---|---|---|
| GR1 | 75 `hhh_Moun` (50) | 79 `HAWK` (0) |
| GR2 | 77 `ThatGold` (50), 39 `asedToMe` (5), 78 `nginTaho` (50) | 79 `HAWK` (0), 25 `CASINO` (0) |
| GR3 | 73 `ouGett_2` (50), 74 `pAnEyeOu` (50), 71 `kSmoky_2` (50), 72 `hatAView` (50), 70 `rHaveYou` (50) | — |
| MC1 | 109 `TheStars` (51), 42 `hThereYo` (5), 107 `BeautyIs` (51) | 25 `CARALARM` (0), 239 `SUBWAY` (0), 204 `POLICE` (0) |
| MC2 | 252 `aseTakeA` (39), 253 `ketPleas` (39) | 46 `FACTORY` (0) |
| MC3 | 106 `ItSDarkH` (51), 45 `meToPapa` (5), 240 `ThatWasA` (39) | 41 `CRANE` (0) |
| SE1 | 234 `ook_Corn` (53), 45 `asedToMe` (5) | 249 `ALittleP` (39), 250 `upiedOut` (39), 245 `sOutTher` (39), 42 `CHICKENS` (0) |
| SE2 | 237 `lHogGrav` (53), 240 `ThatWasG` (39), 236 `orseIsFa` (53), 243 `hWhatYou` (39) | 233 `RRXING` (0), 255 `AINSTEAM` (0), 256 `NWHISTLE` (0), 12 `BIRDS1` (0) |
| SE3 | 238 `EeeIGo_2` (53), 240 `ThatWasG` (39), 253 `haelToSe` (39), 46 `tSTheTic` (5), 247 `oooEeeee` (39) | 11 `NJOPLUCK` (0), 43 `THSCREAM` (0), 198 `IGSQUEAL` (0), 197 `IGSGRUNT` (0), 12 `BIRDS1` (0), 10 `BADVOLIN` (0) |
| BB1 | 245 `AintNoMu` (39) | 86 `TTAKEOFF` (0), 81 `FROGS` (0), 122 `OCEAN` (0) |
| BB2 | 48 `reHaveYo` (5), 247 `SSandI_2` (39), 13 `sIsAPerf` (48), 11 `urfSUp_2` (48) | 122 `OCEAN` (0) |
| BB3 | 49 `05_Bingo` (5), 10 `ouldReti` (48), 14 `tExactly` (48) | 46 `DOGS` (0), 46 `DOGS` (0) |
| BL1 | 53 `enLook_2` (5) | — |
| BL2 | 11 `reIsEver` (49), 15 `eOnThe_2` (49), 17 `wHotAint` (49), 16 `DegreesI` (49) | 209 `PIANO` (0) |
| BL3 | 18 `AGoodPla` (49), 20 `erGrea_4` (49), 12 `sMustBeT` (49) | 10 `BATS` (0), 261 `WINGFLAP` (0), 260 `ATERFALL` (0) |
| MG1 | 107 `atLook_2` (52), 106 `ureIsT_2` (52), 108 `tABeauti` (52) | 24 `BUBBLES` (0) |
| MG2 | 239 `ulYoul_2` (39), 45 `hatSThis` (5) | 10 `BIRDS2` (0) |
| MG3 | 252 `BestGetO` (39) | 202 `RATS` (0), 40 `RICKETS1` (0), 41 `RICKETS2` (0), 76 `FROGS` (0) |
| JT1 | — | 131 `PAVERB` (0) |
| JT2 | — | 101 `MONKEYS` (0) |
| JT3 | — | 38 `CROWD` (0) |

So 198 of the 2,053 places are never asked for on their locale **[E]**: event 17
(6 each), event 26 (4 each), and lines for places or finds that no script of
the three tracks uses.

## All clips

Length at 11,025 Hz. The columns give the clip number in each locale; "—" =
not on that locale.

### Event 0 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `CASINO` | 7.0 s | 25 | — | — | — | — | — | — |
| `HAWK` | 6.8 s | 79 | — | — | — | — | — | — |
| `CARALARM` | 6.5 s | — | 25 | — | — | — | — | — |
| `CRANE` | 6.6 s | — | 41 | — | — | 52 | — | — |
| `FACTORY` | 7.0 s | — | 46 | — | — | — | — | — |
| `POLICE` | 6.9 s | — | 204 | — | — | — | — | — |
| `SUBWAY` | 6.9 s | — | 239 | — | — | — | — | — |
| `BADVOLIN` | 6.8 s | — | — | 10 | — | — | — | — |
| `NJOPLUCK` | 1.2 s | — | — | 11 | — | — | — | — |
| `BIRDS1` | 6.7 s | — | — | 12 | — | — | — | — |
| `CHICKENS` | 7.0 s | — | — | 42 | — | — | — | — |
| `THSCREAM` | 6.5 s | — | — | 43 | — | — | — | — |
| `IGSGRUNT` | 6.6 s | — | — | 197 | — | — | — | — |
| `IGSQUEAL` | 2.0 s | — | — | 198 | — | — | — | — |
| `RRXING` | 7.0 s | — | — | 233 | — | — | — | — |
| `AINSTEAM` | 6.3 s | — | — | 255 | — | — | — | — |
| `NWHISTLE` | 6.5 s | — | — | 256 | — | — | — | — |
| `DOGS` | 6.9 s | — | — | — | 46 | — | — | — |
| `FROGS` | 6.8 s | — | — | — | 81 | — | 76 | — |
| `TTAKEOFF` | 7.0 s | — | — | — | 86 | — | — | — |
| `OCEAN` | 6.6 s | — | — | — | 122 | — | — | — |
| `TLbowwow` | 3.0 s | — | — | — | 258 | — | — | — |
| `BATS` | 7.0 s | — | — | — | — | 10 | — | — |
| `PIANO` | 6.9 s | — | — | — | — | 209 | — | — |
| `ATERFALL` | 6.9 s | — | — | — | — | 260 | — | — |
| `WINGFLAP` | 5.7 s | — | — | — | — | 261 | — | — |
| `BIRDS2` | 6.3 s | — | — | — | — | — | 10 | — |
| `BUBBLES` | 6.5 s | — | — | — | — | — | 24 | — |
| `RICKETS1` | 6.0 s | — | — | — | — | — | 40 | — |
| `RICKETS2` | 6.7 s | — | — | — | — | — | 41 | — |
| `RATS` | 0.8 s | — | — | — | — | — | 202 | — |
| `CROWD` | 6.9 s | — | — | — | — | — | — | 38 |
| `MONKEYS` | 6.9 s | — | — | — | — | — | — | 101 |
| `PAVERB` | 6.7 s | — | — | — | — | — | — | 131 |
| `ATERFALL` | 6.8 s | — | — | — | — | — | — | 247 |

### Event 2 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `OutFor_2` | 1.5 s | 0 | — | 1 | 2 | — | — | — |
| `ReACrowd` | 1.7 s | 1 | — | 2 | 3 | — | — | 3 |
| `HaveFlig` | 1.4 s | 2 | — | — | 6 | — | 5 | 5 |
| `hatARush` | 1.3 s | 3 | — | — | — | 4 | 7 | — |
| `kAndRoll` | 1.3 s | 4 | — | 4 | — | 5 | — | 7 |
| `2_WooHoo` | 1.6 s | 5 | — | 5 | 7 | — | — | — |
| `hWhoNeed` | 2.0 s | 6 | — | — | — | 7 | 8 | 8 |
| `AirBiiii` | 2.5 s | 7 | — | 7 | 8 | — | — | — |
| `onWeAr_4` | 1.2 s | 8 | — | 8 | — | 8 | — | — |
| `aWasThat` | 1.9 s | 9 | — | — | — | 9 | 9 | — |
| `ssive__2` | 1.2 s | — | 0 | — | 0 | — | 0 | 0 |
| `Showboat` | 0.9 s | — | 1 | 0 | 1 | — | — | 1 |
| `reYouToD` | 1.4 s | — | 2 | — | — | 0 | 1 | 2 |
| `tSTheWay` | 1.8 s | — | 3 | 3 | 4 | — | — | — |
| `nition_4` | 0.9 s | — | 4 | — | 5 | — | 2 | — |
| `pAndAway` | 2.0 s | — | 5 | — | — | 1 | 3 | — |
| `HoppinLi` | 2.3 s | — | 6 | — | — | 2 | 4 | 4 |
| `lyBeFree` | 1.6 s | — | 7 | — | — | 3 | 6 | 6 |
| `vityIsOv` | 1.4 s | — | 8 | 6 | — | 6 | — | — |
| `GiantLea` | 2.2 s | — | 9 | 9 | 9 | — | — | 9 |

### Event 3 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `reYaSl_2` | 1.6 s | 10 | — | — | — | 22 | 11 | 10 |
| `reSHeGoi` | 0.8 s | 11 | 10 | 13 | — | — | — | — |
| `terWakeU` | 1.0 s | 12 | — | — | — | 23 | 13 | — |
| `tBeing_2` | 2.2 s | 13 | — | 14 | — | 24 | — | — |
| `nShowThe` | 1.8 s | 14 | — | 15 | 19 | — | — | — |
| `tIsThisA` | 2.7 s | 15 | — | — | — | 25 | — | 12 |
| `wardNotB` | 2.1 s | 16 | — | — | 20 | — | 16 | — |
| `HeDidnTS` | 1.7 s | 17 | — | — | — | 26 | 17 | 13 |
| `DaLeadOu` | 1.2 s | 18 | — | — | — | 27 | — | 14 |
| `tASlapIn` | 1.9 s | 19 | — | 16 | 21 | — | — | 15 |
| `Pathetic` | 1.3 s | 20 | — | 17 | — | 29 | — | 17 |
| `YouSeeTh` | 2.0 s | 21 | — | 20 | 24 | — | — | — |
| `WhatHapp` | 2.5 s | 22 | — | 21 | 25 | — | — | — |
| `DonTJust` | 2.2 s | 23 | — | 24 | — | — | 23 | — |
| `uySCra_4` | 1.5 s | 24 | — | 27 | — | 36 | — | — |
| `YouGoing` | 1.4 s | — | 11 | — | 18 | — | 15 | 11 |
| `ReLookin` | 1.4 s | — | 12 | — | — | 28 | 18 | 16 |
| `ReFallin` | 1.7 s | — | 13 | — | — | 30 | — | 18 |
| `nHitTheG` | 1.5 s | — | 14 | 18 | 22 | — | — | — |
| `tWasPret` | 1.0 s | — | 15 | — | — | 31 | 19 | — |
| `YouGetTh` | 1.2 s | — | 16 | — | — | 32 | 20 | — |
| `isHamste` | 2.0 s | — | 17 | 19 | 23 | — | — | 19 |
| `ShouldLe` | 2.2 s | — | 18 | — | — | 33 | 21 | — |
| `GonnaWin` | 2.2 s | — | 19 | — | 26 | — | — | 20 |
| `uldaBloc` | 1.8 s | — | 20 | 22 | — | 34 | — | — |
| `tSADarnS` | 1.8 s | — | 21 | 23 | 27 | — | — | — |
| `nTSeeHim` | 1.4 s | — | 22 | — | 29 | — | — | 22 |
| `tSRunnin` | 3.0 s | — | 23 | 25 | 30 | — | — | — |
| `etYourSp` | 1.6 s | — | 24 | 26 | — | 35 | — | — |
| `lieveThe` | 2.8 s | — | — | — | 16 | — | 12 | — |
| `essThatG` | 1.8 s | — | — | — | 17 | — | 14 | — |
| `_OhGreat` | 1.3 s | — | — | — | 28 | — | 22 | 21 |

### Event 4 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `yNiceNow` | 1.2 s | 26 | 27 | — | — | — | — | — |
| `tSHowAcc` | 2.1 s | 27 | — | 30 | — | — | — | — |
| `sAinTNoM` | 1.7 s | 28 | — | — | — | — | 29 | 27 |
| `inkHeLik` | 1.4 s | 29 | — | 32 | — | — | — | 30 |
| `pYourPos` | 0.9 s | 30 | 32 | — | — | — | — | — |
| `TLetHimP` | 1.0 s | 31 | — | — | 36 | — | — | — |
| `CB29_Ooh` | 0.6 s | 32 | — | — | — | — | — | 31 |
| `ItSGetti` | 1.6 s | 33 | — | 35 | 40 | — | — | — |
| `PassTheP` | 1.8 s | 34 | 36 | — | — | — | — | 33 |
| `wEmWhoDa` | 1.3 s | 35 | 38 | — | — | — | — | 35 |
| `yyHazzar` | 2.0 s | 36 | — | 39 | — | — | — | — |
| `TheseGuy` | 1.7 s | 37 | — | 40 | — | — | — | — |
| `AreTheyR` | 2.4 s | 38 | — | — | — | 51 | — | 37 |
| `tHeComeS` | 2.0 s | — | 26 | — | 31 | — | — | 23 |
| `tDidHeNe` | 1.8 s | — | 28 | — | — | 37 | — | 24 |
| `tWereYou` | 1.9 s | — | 29 | 28 | — | 38 | — | — |
| `reSEnoug` | 2.2 s | — | 30 | 29 | 32 | — | — | — |
| `VerySpor` | 1.7 s | — | 31 | — | 34 | — | — | 28 |
| `tWasALov` | 1.4 s | — | 33 | 33 | 38 | — | — | — |
| `30_Yeoch` | 0.7 s | — | 34 | 34 | 39 | — | — | — |
| `nTakeImO` | 1.7 s | — | 35 | 36 | 41 | — | — | — |
| `hDonTLet` | 1.8 s | — | 37 | — | — | 46 | — | 34 |
| `yReMixin` | 1.5 s | — | 39 | — | — | 48 | — | — |
| `dYourGro` | 1.5 s | — | 40 | — | — | 50 | — | — |
| `yISaidEa` | 2.8 s | — | — | 31 | — | 42 | 30 | — |
| `tWasMean` | 1.9 s | — | — | 37 | — | 47 | — | — |
| `PaintSFl` | 2.2 s | — | — | 38 | 43 | — | 37 | — |
| `_CheckIm` | 0.8 s | — | — | 41 | — | 49 | — | — |
| `YouGonna` | 1.4 s | — | — | — | 33 | — | 27 | 25 |
| `ernTSp_2` | 1.6 s | — | — | — | 35 | — | 31 | 29 |
| `6_GiSome` | 1.0 s | — | — | — | 37 | — | 33 | — |
| `TheyReMe` | 1.9 s | — | — | — | 42 | — | 36 | — |
| `ingForPi` | 1.5 s | — | — | — | 44 | — | 38 | 36 |
| `kAtEmLoc` | 1.8 s | — | — | — | 45 | — | 39 | — |
| `akItUpBr` | 1.7 s | — | — | — | — | 39 | 25 | — |
| `tYouDidn` | 1.3 s | — | — | — | — | 40 | 26 | — |
| `iiiThePa` | 1.2 s | — | — | — | — | 41 | 28 | 26 |
| `MuckinWi` | 1.8 s | — | — | — | — | 43 | 32 | — |
| `GettinDi` | 1.6 s | — | — | — | — | 44 | 34 | 32 |
| `tLlLeave` | 0.9 s | — | — | — | — | 45 | 35 | — |

### Event 5 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `asedToMe` | 1.0 s | 39 | — | 45 | — | — | — | — |
| `ughtYouC` | 2.1 s | 40 | — | — | — | 54 | 44 | — |
| `tSTheTic` | 1.1 s | 41 | — | 46 | 50 | — | — | — |
| `hThereYo` | 1.5 s | — | 42 | — | 47 | — | — | 39 |
| `reHaveYo` | 1.7 s | — | 43 | — | 48 | — | — | 40 |
| `05_Bingo` | 0.9 s | — | 44 | — | 49 | — | 43 | — |
| `meToPapa` | 1.1 s | — | 45 | 47 | — | 56 | — | — |
| `enLook_2` | 1.4 s | — | — | 44 | — | 53 | 42 | — |
| `hatSThis` | 0.7 s | — | — | — | — | 55 | 45 | 41 |

### Event 6 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `sIsJustL` | 1.4 s | 42 | — | 48 | — | — | — | — |
| `intInThe` | 1.7 s | 43 | — | — | 51 | — | — | 42 |
| `TBlowItH` | 1.3 s | 44 | — | — | — | — | — | 43 |
| `TGetCock` | 1.4 s | 45 | — | 49 | — | 57 | — | — |
| `eARabbit` | 2.3 s | 46 | — | — | 56 | — | — | 47 |
| `odToBe_2` | 1.2 s | 47 | 51 | — | — | — | — | 49 |
| `eShallPa` | 1.2 s | 48 | — | — | 58 | — | 49 | — |
| `tSavoi_2` | 1.7 s | 49 | — | 56 | — | — | 54 | — |
| `sAinTThe` | 2.0 s | — | 47 | 50 | 54 | — | — | — |
| `TGetCock` | 2.9 s | — | 48 | — | 55 | — | — | 46 |
| `lHereWeA` | 2.8 s | — | 49 | 51 | — | 59 | — | — |
| `Pressure` | 1.1 s | — | 50 | — | 57 | — | — | 48 |
| `hSweetSw` | 2.6 s | — | 52 | — | — | 62 | 53 | — |
| `ooeeeFas` | 3.5 s | — | 53 | — | — | 63 | — | — |
| `wnsTheTr` | 1.1 s | — | 54 | — | 60 | — | — | 51 |
| `GotAQual` | 1.7 s | — | 55 | 54 | — | 64 | — | — |
| `enuityTr` | 2.3 s | — | 56 | 55 | — | 65 | — | — |
| `gOfTheRo` | 1.2 s | — | — | 52 | — | 60 | 50 | — |
| `fTheHi_2` | 1.1 s | — | — | 53 | — | 61 | 52 | — |
| `IStopPed` | 1.8 s | — | — | 57 | — | 66 | 55 | — |
| `onTChoke` | 1.4 s | — | — | — | 52 | — | 46 | 44 |
| `DonTYouM` | 2.0 s | — | — | — | 53 | — | 47 | 45 |
| `ryDogDoe` | 2.4 s | — | — | — | 59 | — | 51 | 50 |
| `pUpThePa` | 2.0 s | — | — | — | — | 58 | 48 | — |

### Event 7 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `standing` | 1.5 s | 50 | 57 | 58 | 61 | 67 | 56 | 52 |
| `ToFinish` | 1.2 s | 51 | 58 | 59 | 62 | 68 | 57 | 53 |
| `oProudOf` | 1.9 s | 52 | 59 | 60 | 63 | 69 | 58 | 54 |
| `DoneIt_3` | 1.0 s | 53 | 60 | 61 | 64 | 70 | 59 | 55 |
| `9_YouWon` | 1.0 s | 54 | 61 | 62 | 65 | 71 | 60 | 56 |
| `tasticFi` | 1.8 s | 55 | 62 | 63 | 66 | 72 | 61 | 57 |
| `elievabl` | 1.9 s | 56 | 63 | 64 | 67 | 73 | 62 | 58 |

### Event 8 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `tWasPret` | 1.4 s | 57 | 64 | 65 | 68 | 74 | 63 | 59 |
| `ingAtB_2` | 1.7 s | 58 | 65 | 66 | 69 | 75 | 64 | 60 |
| `LlGetEmN` | 1.2 s | 59 | 66 | 67 | 70 | 76 | 65 | 61 |
| `Believ_3` | 0.8 s | 60 | 67 | 68 | 71 | 77 | 66 | 62 |
| `lYouShow` | 1.6 s | 61 | 68 | 69 | 72 | 78 | 67 | 63 |
| `DidnTWin` | 1.9 s | 62 | 69 | 70 | 73 | 79 | 68 | 64 |

### Event 9 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `ottaDoBe` | 1.6 s | 63 | 70 | 71 | 74 | 80 | 69 | 65 |
| `_Finally` | 1.0 s | 64 | 71 | 72 | 75 | 81 | 70 | 66 |
| `Effort_5` | 1.8 s | 65 | 72 | 73 | 76 | 82 | 71 | 67 |
| `SAlway_2` | 1.6 s | 66 | 73 | 74 | 77 | 83 | 72 | 68 |
| `GoodHu_3` | 2.3 s | 67 | 74 | 75 | 78 | 84 | 73 | 69 |
| `GaveItTh` | 2.3 s | 68 | 75 | 76 | 79 | 85 | 74 | 70 |
| `eyYouFin` | 2.2 s | 69 | 76 | 77 | 80 | 86 | 75 | 71 |

### Event 11 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `wSomeSki` | 1.9 s | 80 | 77 | 78 | 82 | 87 | 77 | 72 |
| `03_Loser` | 0.9 s | 81 | 78 | 79 | 83 | 88 | 78 | 73 |
| `G04_Woos` | 0.8 s | 82 | 79 | 80 | 84 | 89 | 79 | 74 |
| `ItDonTAb` | 1.7 s | 83 | 80 | 81 | 85 | 90 | 80 | 75 |

### Event 12 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `ienceCom` | 1.8 s | 84 | 81 | 82 | 87 | 91 | 81 | 76 |
| `llBeSo_2` | 2.0 s | 85 | 82 | 83 | 88 | 92 | 82 | 77 |
| `TMakeThe` | 1.7 s | 86 | 83 | 84 | 89 | 93 | 83 | 78 |
| `ourTed_2` | 2.0 s | 87 | 84 | 85 | 90 | 94 | 84 | 79 |
| `TLookBeh` | 0.9 s | 88 | 85 | 86 | 91 | 95 | 85 | 80 |
| `onSaysFa` | 3.0 s | 89 | 86 | 87 | 92 | 96 | 86 | 81 |
| `NeedTrai` | 1.6 s | 90 | 87 | 88 | 93 | 97 | 87 | 82 |
| `reSYourW` | 0.8 s | 91 | 88 | 89 | 94 | 98 | 88 | 83 |
| `uReSha_2` | 3.3 s | 92 | 89 | 90 | 95 | 99 | 89 | 84 |
| `TItPastY` | 1.7 s | 93 | 90 | 91 | 96 | 100 | 90 | 85 |
| `DidnTEat` | 2.5 s | 94 | 91 | 92 | 97 | 101 | 91 | 86 |
| `NotYourF` | 2.6 s | 95 | 92 | 93 | 98 | 102 | 92 | 87 |
| `y_TheRul` | 2.3 s | 96 | 93 | 94 | 99 | 103 | 93 | 88 |
| `form_And` | 2.6 s | 97 | 94 | 95 | 100 | 104 | 94 | 89 |
| `veryoneJ` | 1.8 s | 98 | 95 | 96 | 101 | 105 | 95 | 90 |

### Event 14 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `inkYourO` | 2.9 s | 99 | — | 97 | — | — | — | — |
| `ItYouS_2` | 1.4 s | 100 | — | — | — | — | 96 | — |
| `ReTooCau` | 1.9 s | 101 | — | — | — | — | — | 92 |
| `unninLik` | 2.2 s | 102 | 98 | — | — | — | — | 96 |
| `sStrateg` | 2.3 s | 103 | 100 | — | — | — | — | — |
| `YouMan_2` | 1.0 s | 104 | — | 101 | — | — | — | — |
| `kHasDese` | 1.7 s | 105 | 103 | — | — | — | — | — |
| `uLackT_2` | 2.0 s | 106 | — | — | 109 | — | — | — |
| `TheDarkH` | 1.4 s | 107 | — | 103 | — | — | — | — |
| `GotToB_2` | 2.3 s | — | 96 | — | 103 | — | — | 94 |
| `unninSof` | 2.6 s | — | 97 | — | — | 112 | — | — |
| `SlowerTh` | 2.5 s | — | 99 | — | 105 | — | — | 97 |
| `nessin_3` | 2.0 s | — | 101 | — | 106 | — | — | 98 |
| `sAWoef_2` | 1.7 s | — | 102 | — | 107 | — | — | 99 |
| `oweringM` | 2.8 s | — | 104 | 102 | — | 113 | — | — |
| `_GiddyUp` | 0.7 s | — | 105 | — | — | 115 | — | — |
| `gratulat` | 1.7 s | — | — | 98 | — | 110 | — | — |
| `SeeThePr` | 2.8 s | — | — | 99 | 104 | — | — | 95 |
| `DrivingS` | 3.0 s | — | — | 100 | 108 | — | — | — |
| `heBright` | 2.4 s | — | — | — | 102 | — | 101 | — |
| `TWorryWe` | 2.9 s | — | — | — | 110 | — | 104 | — |
| `SGetRoll` | 1.2 s | — | — | — | 111 | — | 105 | — |
| `tYouWait` | 1.3 s | — | — | — | — | 106 | 97 | 91 |
| `nPokey_2` | 1.1 s | — | — | — | — | 107 | 98 | — |
| `lBoreMan` | 1.6 s | — | — | — | — | 108 | 99 | — |
| `chOutTur` | 2.6 s | — | — | — | — | 109 | 100 | 93 |
| `tinInThe` | 1.4 s | — | — | — | — | 111 | 102 | — |
| `thIsDw_2` | 1.4 s | — | — | — | — | 114 | 103 | 100 |

### Event 15 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `tLapFell` | 1.3 s | 108 | 110 | 104 | 112 | 116 | 109 | 102 |
| `AShootou` | 1.8 s | 109 | 111 | 105 | 113 | 117 | 110 | 103 |
| `SGonnaWi` | 1.1 s | 110 | 112 | 106 | 114 | 118 | 111 | 104 |
| `ThisIsRa` | 1.9 s | 111 | 113 | 107 | 115 | 119 | 112 | 105 |
| `nWinThis` | 1.8 s | 112 | 114 | 108 | 116 | 120 | 113 | 106 |
| `eItAClea` | 1.7 s | 113 | 115 | 109 | 117 | 121 | 114 | 107 |
| `ThisIsIt` | 0.8 s | 114 | 116 | 110 | 118 | 122 | 115 | 108 |
| `eAnEffor` | 1.2 s | 115 | 117 | 111 | 119 | 123 | 116 | 109 |
| `wEmWhatY` | 1.6 s | 116 | 118 | 112 | 120 | 124 | 117 | 110 |
| `eMoreAro` | 2.0 s | 117 | 119 | 113 | 121 | 125 | 118 | 111 |

### Event 16 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `TYouFeel` | 1.5 s | 118 | 120 | 114 | 123 | 126 | 119 | 112 |
| `tCount_3` | 1.4 s | 119 | 121 | 115 | 124 | 127 | 120 | 113 |
| `eGoodUse` | 1.5 s | 120 | 122 | 116 | 125 | 128 | 121 | 114 |
| `tWasTooE` | 1.3 s | 121 | 123 | 117 | 126 | 129 | 122 | 115 |
| `0_OhYeah` | 1.1 s | 122 | 124 | 118 | 127 | 130 | 123 | 116 |
| `dersKeep` | 1.3 s | 123 | 125 | 119 | 128 | 131 | 124 | 117 |
| `LessForT` | 1.3 s | 124 | 126 | 120 | 129 | 132 | 125 | 118 |
| `ItDidnTC` | 2.3 s | 125 | 127 | 121 | 130 | 133 | 126 | 119 |
| `LetSRock` | 1.1 s | 126 | 128 | 122 | 131 | 134 | 127 | 120 |
| `kOutEver` | 1.1 s | 127 | 129 | 123 | 132 | 135 | 128 | 121 |
| `HereWeGo` | 1.2 s | 128 | 130 | 124 | 133 | 136 | 129 | 122 |
| `mmGood_3` | 1.8 s | 129 | 131 | 125 | 134 | 137 | 130 | 123 |
| `aChing_2` | 0.8 s | 130 | 132 | 126 | 135 | 138 | 131 | 124 |
| `sLooksPr` | 1.6 s | 131 | 133 | 127 | 136 | 139 | 132 | 125 |
| `_Sweet_3` | 1.0 s | 132 | 134 | 128 | 137 | 140 | 133 | 126 |
| `ooowwwTi` | 1.4 s | 133 | 135 | 129 | 138 | 141 | 134 | 127 |
| `TheGames` | 1.8 s | 134 | 136 | 130 | 139 | 142 | 135 | 128 |
| `27_Great` | 0.8 s | 135 | 137 | 131 | 140 | 143 | 136 | 129 |
| `HoooYeah` | 1.2 s | 136 | 138 | 132 | 141 | 144 | 137 | 130 |

### Event 17 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `reYouMad` | 1.1 s | 137 | — | 134 | — | 146 | — | 135 |
| `ItSometh` | 1.9 s | 138 | — | 135 | — | 147 | — | — |
| `MayToddl` | 1.9 s | 139 | — | — | — | 148 | 140 | — |
| `rBehavio` | 4.5 s | 140 | — | — | 144 | — | 142 | — |
| `tThatO_2` | 2.4 s | 141 | — | 136 | 146 | — | — | — |
| `istYouSn` | 2.8 s | 142 | — | 137 | — | 150 | — | — |
| `aseStopT` | 1.5 s | — | 139 | 133 | 142 | — | — | 132 |
| `tIsYourP` | 2.3 s | — | 140 | — | — | 145 | 138 | 133 |
| `pOffYouI` | 2.1 s | — | 141 | — | 143 | — | 139 | 134 |
| `MayStopT` | 2.0 s | — | 142 | — | — | 149 | 141 | 136 |
| `ndYouAre` | 1.0 s | — | 143 | — | 145 | — | 143 | — |
| `verHap_2` | 2.2 s | — | 144 | 138 | 147 | — | — | 137 |

### Event 18 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `HowTheyL` | 1.3 s | 143 | 145 | 139 | 148 | 151 | 144 | 138 |
| `eSALittl` | 1.6 s | 144 | 146 | 140 | 149 | 152 | 145 | 139 |
| `_FireOne` | 1.2 s | 145 | 147 | 141 | 150 | 153 | 146 | 140 |
| `ATurtleI` | 1.6 s | 146 | 148 | 142 | 151 | 154 | 147 | 141 |
| `lNeedABi` | 2.3 s | 147 | 149 | 143 | 152 | 155 | 148 | 142 |
| `OurSecre` | 1.8 s | 148 | 150 | 144 | 153 | 156 | 149 | 143 |
| `cialBlen` | 2.0 s | 149 | 151 | 145 | 154 | 157 | 150 | 144 |

### Event 19 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `Ruthle_4` | 1.3 s | 158 | 160 | 154 | 163 | 166 | 159 | 153 |
| `illOut_2` | 0.9 s | 159 | 161 | 155 | 164 | 167 | 160 | 154 |
| `llDude_2` | 0.9 s | 160 | 162 | 156 | 165 | 168 | 161 | 155 |
| `tLlCoolH` | 1.4 s | 161 | 163 | 157 | 166 | 169 | 162 | 156 |
| `eEmOutBu` | 1.2 s | 162 | 164 | 158 | 167 | 170 | 163 | 157 |
| `terizeEm` | 1.1 s | 163 | 165 | 159 | 168 | 171 | 164 | 158 |
| `yColdSna` | 1.5 s | 164 | 166 | 160 | 169 | 172 | 165 | 159 |
| `STheFish` | 1.8 s | 165 | 167 | 161 | 170 | 173 | 166 | 160 |
| `lloToO_2` | 2.2 s | 166 | 168 | 162 | 171 | 174 | 167 | 161 |

### Event 20 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `ReInvinc` | 2.2 s | 167 | 169 | 163 | 172 | 175 | 168 | 162 |
| `ernaut_2` | 1.2 s | 168 | 170 | 164 | 173 | 176 | 169 | 163 |
| `minateEm` | 1.0 s | 169 | 171 | 165 | 174 | 177 | 170 | 164 |
| `I22_Yeah` | 1.2 s | 170 | 172 | 166 | 175 | 178 | 171 | 165 |
| `AboutTim` | 1.2 s | 171 | 173 | 167 | 176 | 179 | 172 | 166 |
| `lRight_3` | 2.2 s | 172 | 174 | 168 | 177 | 180 | 173 | 167 |
| `eForTaki` | 2.2 s | 173 | 175 | 169 | 178 | 181 | 174 | 168 |
| `sJustGon` | 1.9 s | 174 | 176 | 170 | 179 | 182 | 175 | 169 |

### Event 21 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `lSpeedAh` | 1.2 s | 179 | 181 | 175 | 184 | 187 | 180 | 174 |
| `ightItUp` | 0.8 s | 180 | 182 | 176 | 185 | 188 | 181 | 175 |
| `_FlameOn` | 1.1 s | 181 | 183 | 177 | 186 | 189 | 182 | 176 |
| `oreCruis` | 1.7 s | 182 | 184 | 178 | 187 | 190 | 183 | 177 |
| `PutThatT` | 1.1 s | 183 | 185 | 179 | 188 | 191 | 184 | 178 |
| `hTurnItO` | 1.4 s | 184 | 186 | 180 | 189 | 192 | 185 | 179 |
| `inItUpAN` | 1.5 s | 185 | 187 | 181 | 190 | 193 | 186 | 180 |
| `reSTheKi` | 1.5 s | 186 | 188 | 182 | 191 | 194 | 187 | 181 |

### Event 22 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `ckGoldTe` | 2.6 s | 187 | 189 | — | 192 | 195 | 188 | 182 |
| `ButSwe_3` | 1.2 s | 188 | 190 | 183 | 193 | 196 | 189 | 183 |
| `tAGivinS` | 1.3 s | 189 | 191 | 184 | 194 | — | 190 | 184 |
| `ollItOut` | 1.1 s | 190 | 192 | 185 | 195 | 197 | 191 | 185 |

### Event 23 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `rmsABrew` | 1.3 s | 150 | 152 | 146 | 155 | 158 | 151 | 145 |
| `hBehindY` | 1.3 s | 151 | 153 | 147 | 156 | 159 | 152 | 146 |
| `asFilthy` | 2.0 s | 152 | 154 | 148 | 157 | 160 | 153 | 147 |
| `eComesSo` | 1.1 s | 153 | 155 | 149 | 158 | 161 | 154 | 148 |
| `eededAGo` | 1.2 s | 154 | 156 | 150 | 159 | 162 | 155 | 149 |
| `tunkBadE` | 1.5 s | 155 | 157 | 151 | 160 | 163 | 156 | 150 |
| `ombsAway` | 1.5 s | 156 | 158 | 152 | 161 | 164 | 157 | 151 |
| `tSSometh` | 1.5 s | 157 | 159 | 153 | 162 | 165 | 158 | 152 |

### Event 24 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `ShallCli` | 2.8 s | 191 | 193 | 186 | 196 | 198 | 192 | 186 |
| `ShowEmYo` | 1.8 s | 192 | 194 | 187 | 197 | 199 | 193 | 187 |
| `eToMakeY` | 1.5 s | 193 | 195 | 188 | 198 | 200 | 194 | 188 |
| `seTiresL` | 1.4 s | 194 | 196 | 189 | 199 | 201 | 195 | 189 |
| `aCunning` | 1.6 s | 195 | 197 | 190 | 200 | 202 | 196 | 190 |

### Event 25 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `wOnThatS` | 1.5 s | 196 | 198 | 191 | 201 | 203 | 197 | 191 |
| `GonnaH_5` | 1.2 s | 197 | 199 | 192 | 202 | 204 | 198 | 192 |
| `daBingBa` | 1.5 s | 198 | 200 | 193 | 203 | 205 | 199 | 193 |
| `yAhhhhhh` | 1.4 s | 199 | 201 | 194 | 204 | 206 | 200 | 194 |
| `nnpleasa` | 2.2 s | 200 | 202 | 195 | 205 | 207 | — | 195 |
| `sterScre` | 1.6 s | 201 | 203 | 196 | 206 | 208 | 201 | 196 |

### Event 26 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `isionsDe` | 1.9 s | 175 | 177 | 171 | 180 | 183 | 176 | 170 |
| `tWereThe` | 1.4 s | 176 | 178 | 172 | 181 | 184 | 177 | 171 |
| `ughter_1` | 2.5 s | 177 | 179 | 173 | 182 | 185 | 178 | 172 |
| `ughter_2` | 1.4 s | 178 | 180 | 174 | 183 | 186 | 179 | 173 |

### Event 29 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `hLookWha` | 1.5 s | 202 | 205 | 199 | 207 | 210 | 203 | 197 |
| `AreYouSl` | 1.2 s | 203 | 206 | 200 | 208 | 211 | 204 | 198 |
| `fHappyBi` | 2.1 s | 204 | 207 | 201 | 209 | 212 | 205 | 199 |
| `mpOrTw_2` | 1.2 s | 205 | 208 | 202 | 210 | 213 | 206 | 200 |

### Event 30 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `reDThatC` | 0.9 s | 213 | 216 | 210 | 218 | 221 | 214 | 208 |
| `GonnaTak` | 1.0 s | 214 | 217 | 211 | 219 | 222 | 215 | 209 |
| `rrrTurnD` | 2.6 s | 215 | 218 | 212 | 220 | 223 | 216 | 210 |
| `AreSoCoo` | 1.9 s | 216 | 219 | 213 | 221 | 224 | 217 | 211 |
| `ReSoSlow` | 2.2 s | 217 | 220 | 214 | 222 | 225 | 218 | 212 |
| `YouReRea` | 1.7 s | 218 | 221 | 215 | 223 | 226 | 219 | 213 |
| `rrrTurnU` | 2.0 s | 219 | 222 | 216 | 224 | 227 | 220 | 214 |
| `SaidNeat` | 1.5 s | 220 | 223 | 217 | 225 | 228 | 221 | 215 |

### Event 33 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `Whoops_2` | 0.6 s | 221 | 224 | 218 | 226 | 229 | 222 | 216 |
| `ldnTAvoi` | 1.1 s | 222 | 225 | 219 | 227 | 230 | 223 | 217 |
| `nTWinT_2` | 1.8 s | 223 | 226 | 220 | 228 | 231 | 224 | 218 |
| `tSTheSho` | 1.7 s | 224 | 227 | 221 | 229 | 232 | 225 | 219 |
| `Attentio` | 1.3 s | 225 | 228 | 222 | 230 | 233 | 226 | 220 |
| `ellRacin` | 1.4 s | 226 | 229 | 223 | 231 | 234 | 227 | 221 |
| `erIntoTh` | 2.9 s | 227 | 230 | 224 | 232 | 235 | 228 | 222 |

### Event 34 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `3_ElNino` | 0.9 s | 206 | 209 | 203 | 211 | 214 | 207 | 201 |
| `erThat_2` | 1.5 s | 207 | 210 | 204 | 212 | 215 | 208 | 202 |
| `tALittle` | 2.1 s | 208 | 211 | 205 | 213 | 216 | 209 | 203 |
| `pperyWhe` | 1.4 s | 209 | 212 | 206 | 214 | 217 | 210 | 204 |
| `_ItSRain` | 1.7 s | 210 | 213 | 207 | 215 | 218 | 211 | 205 |
| `LegumeHa` | 2.3 s | 211 | 214 | 208 | 216 | 219 | 212 | 206 |
| `AtLeastY` | 1.5 s | 212 | 215 | 209 | 217 | 220 | 213 | 207 |

### Event 36 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `tAinTFai` | 0.9 s | 228 | 231 | 225 | 233 | 236 | 229 | 223 |
| `T31_Oooh` | 0.8 s | 229 | 232 | 226 | 234 | 237 | 230 | 224 |
| `PT32_Ugh` | 0.7 s | 230 | 233 | 227 | 235 | 238 | 231 | 225 |
| `ThatHurt` | 1.2 s | 231 | 234 | 228 | 236 | 239 | 232 | 226 |
| `WereAski` | 1.4 s | 232 | 235 | 229 | 237 | 240 | 233 | 227 |
| `Remember` | 1.4 s | 233 | 236 | 230 | 238 | 241 | 234 | 228 |
| `ereSAl_2` | 2.0 s | 234 | 237 | 231 | 239 | 242 | 235 | 229 |
| `7_HangOn` | 1.1 s | 235 | 238 | 232 | 240 | 243 | 236 | 230 |

### Event 39 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `ThatWasA` | 1.9 s | 236 | 240 | 239 | 242 | 244 | 237 | 231 |
| `ThatWasG` | 2.0 s | 237 | 241 | 240 | 243 | 245 | 238 | 232 |
| `ulYoul_2` | 1.7 s | 238 | 242 | 241 | 244 | 246 | 239 | 233 |
| `AintNoMu` | 1.5 s | 239 | 243 | 242 | 245 | 247 | 240 | 234 |
| `hWhatYou` | 2.2 s | 240 | 244 | 243 | 246 | 248 | 241 | 235 |
| `SSandI_2` | 2.2 s | 241 | 245 | 244 | 247 | 249 | 242 | 236 |
| `sOutTher` | 1.0 s | 242 | 246 | 245 | 248 | 250 | 243 | 237 |
| `tsThatSm` | 2.0 s | 243 | 247 | 246 | 249 | 251 | 244 | 238 |
| `oooEeeee` | 1.6 s | 244 | 248 | 247 | 250 | 252 | 245 | 239 |
| `sMudsFor` | 1.4 s | 245 | 249 | 248 | 251 | 253 | 246 | 240 |
| `ALittleP` | 1.9 s | 246 | 250 | 249 | 252 | 254 | 247 | 241 |
| `upiedOut` | 1.0 s | 247 | 251 | 250 | 253 | 255 | 248 | 242 |
| `aseTakeA` | 1.3 s | 248 | 252 | 251 | 254 | 256 | 249 | 243 |
| `ketPleas` | 0.9 s | 249 | 253 | 252 | 255 | 257 | 250 | 244 |
| `haelToSe` | 1.7 s | 250 | 254 | 253 | 256 | 258 | 251 | 245 |
| `BestGetO` | 1.3 s | 251 | 255 | 254 | 257 | 259 | 252 | 246 |

### Event 42 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `CockyDid` | 1.0 s | 252 | — | — | — | — | 256 | — |
| `TGoGetti` | 3.1 s | 253 | 258 | — | — | — | — | 251 |
| `aTreatYo` | 1.8 s | 254 | — | — | — | — | — | — |
| `oYouRe_2` | 2.4 s | 255 | — | — | — | 268 | — | — |
| `TWorryAb` | 3.5 s | 256 | — | — | — | 269 | — | 253 |
| `_Amateur` | 0.9 s | 257 | 262 | — | — | — | — | — |
| `YouFoo_2` | 2.0 s | 258 | — | — | 267 | — | — | — |
| `ngsJustA` | 2.0 s | 259 | 263 | — | — | — | — | 257 |
| `YouAreCl` | 2.2 s | 260 | — | 263 | — | 271 | — | — |
| `YouReAMi` | 2.0 s | 261 | — | — | — | — | 263 | 258 |
| `tACalami` | 1.8 s | 262 | 265 | — | — | — | — | — |
| `nManShak` | 1.8 s | 263 | — | — | — | — | 266 | — |
| `tWasFunN` | 2.1 s | 264 | — | 269 | — | — | — | — |
| `aStopThe` | 2.6 s | 265 | — | 270 | — | — | 267 | — |
| `CallYour` | 2.0 s | — | 256 | 258 | — | 264 | — | — |
| `tSNotRac` | 1.4 s | — | 257 | — | — | 265 | — | 250 |
| `UseOfBra` | 2.5 s | — | 259 | — | 264 | — | — | 254 |
| `BetterWo` | 1.6 s | — | 260 | 262 | — | 270 | — | — |
| `tWasInev` | 1.3 s | — | 261 | — | 266 | — | — | 256 |
| `tWasIllA` | 1.8 s | — | 264 | 264 | 268 | — | — | — |
| `meForD_2` | 2.5 s | — | 266 | — | — | 272 | — | — |
| `ckPlease` | 1.1 s | — | 267 | 266 | 270 | — | — | — |
| `mAtEleve` | 1.3 s | — | 268 | — | 271 | — | — | 259 |
| `mYouSeem` | 2.2 s | — | 269 | — | — | 274 | — | — |
| `adkill_5` | 1.1 s | — | 270 | — | — | 275 | — | — |
| `eNobodyS` | 1.4 s | — | — | 257 | 259 | — | — | — |
| `tDaddyDi` | 2.7 s | — | — | 259 | — | 266 | 257 | — |
| `nPotHole` | 1.3 s | — | — | 260 | — | 267 | 258 | — |
| `hat_Hurt` | 1.8 s | — | — | 261 | 263 | — | 261 | — |
| `yDidnTTe` | 1.9 s | — | — | 265 | 269 | — | — | — |
| `adkill_6` | 1.1 s | — | — | 267 | 273 | — | — | — |
| `_Harsh_3` | 0.8 s | — | — | 268 | — | 276 | — | 262 |
| `zledByTh` | 1.4 s | — | — | — | 260 | — | 255 | 249 |
| `sAinTThe` | 2.1 s | — | — | — | 261 | — | 259 | — |
| `hGuessIt` | 2.3 s | — | — | — | 262 | — | 260 | 252 |
| `YouWereD` | 1.9 s | — | — | — | 265 | — | 262 | 255 |
| `taPickIt` | 1.7 s | — | — | — | 272 | — | 264 | 260 |
| `inkYouBr` | 1.6 s | — | — | — | — | 262 | 253 | 248 |
| `arrassin` | 1.2 s | — | — | — | — | 263 | 254 | — |
| `DoubleTi` | 1.9 s | — | — | — | — | 273 | 265 | 261 |

### Event 43 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `tHaveB_2` | 2.0 s | 266 | — | 271 | — | — | — | — |
| `oSNext_2` | 1.2 s | 267 | — | 274 | 278 | — | — | — |
| `eepThe_2` | 1.6 s | 268 | — | 275 | 279 | — | — | — |
| `pAsideGr` | 1.8 s | 269 | — | 276 | — | 279 | — | — |
| `nderIfHe` | 2.0 s | 270 | — | — | 280 | — | — | 269 |
| `uldnTH_2` | 2.2 s | 271 | — | — | — | 280 | — | 270 |
| `dMoveKee` | 1.6 s | 272 | — | — | — | 281 | 271 | — |
| `atNowDon` | 1.6 s | 273 | 274 | — | — | — | 272 | — |
| `inkYouMa` | 1.4 s | 274 | — | — | — | 283 | 274 | — |
| `eGotALiv` | 1.6 s | 275 | — | — | — | — | 277 | — |
| `eeHeroic` | 2.2 s | 276 | — | 283 | — | 289 | — | — |
| `HeIsPoli` | 2.2 s | 277 | — | — | 285 | — | — | 274 |
| `ScuseYou` | 1.2 s | 278 | — | — | 286 | — | 281 | — |
| `inkYouHu` | 2.7 s | — | 271 | — | — | 278 | — | 265 |
| `otAHotsh` | 2.6 s | — | 272 | 273 | 276 | — | — | 267 |
| `HePedals` | 2.0 s | — | 273 | — | 277 | — | — | 268 |
| `dToDoI_2` | 2.3 s | — | 275 | — | — | 282 | 273 | — |
| `ovinOnUp` | 1.2 s | — | 276 | 277 | 281 | — | — | — |
| `erDaysDu` | 1.5 s | — | 277 | — | — | 285 | 276 | — |
| `tSRightY` | 2.2 s | — | 278 | 280 | 283 | — | — | — |
| `eHeHeeeI` | 2.9 s | — | 279 | — | 284 | — | 279 | — |
| `ongSucke` | 1.7 s | — | 280 | 281 | — | 287 | — | — |
| `tSTheSpi` | 1.1 s | — | 281 | 282 | — | 288 | — | — |
| `ustinOut` | 1.1 s | — | 282 | 284 | — | 290 | — | — |
| `BlowinTh` | 2.0 s | — | 283 | — | — | 291 | — | 273 |
| `YaAtTheF` | 1.4 s | — | 284 | 285 | 287 | — | — | — |
| `lNowDonT` | 1.8 s | — | 285 | — | 288 | — | 282 | — |
| `Drivin_2` | 2.5 s | — | — | 272 | 275 | — | 270 | 266 |
| `BuhBye_3` | 0.7 s | — | — | 278 | — | 284 | 275 | 271 |
| `kinEmOff` | 2.3 s | — | — | 279 | 282 | — | 278 | — |
| `asHeDo_2` | 2.4 s | — | — | — | 274 | — | 269 | 264 |
| `stGearIs` | 2.3 s | — | — | — | — | 277 | 268 | 263 |
| `oveDaG_2` | 1.8 s | — | — | — | — | 286 | 280 | 272 |

### Event 44 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `ieveab_3` | 1.6 s | 279 | 286 | 286 | 289 | 292 | 283 | 275 |
| `sAinTGon` | 1.4 s | 280 | 287 | 287 | 290 | 293 | 284 | 276 |
| `tWhatIsH` | 1.4 s | 281 | 288 | 288 | 291 | 294 | 285 | 277 |
| `ReGoingT` | 1.5 s | 282 | 289 | 289 | 292 | 295 | 286 | 278 |
| `GonnaHur` | 1.6 s | 283 | 290 | 290 | 293 | 296 | 287 | 279 |
| `NowThatS` | 2.0 s | 284 | 291 | 291 | 294 | 297 | 288 | 280 |
| `sIsInsan` | 1.7 s | 285 | 292 | 292 | 295 | 298 | 289 | 281 |
| `_Madness` | 1.2 s | 286 | 293 | 293 | 296 | 299 | 290 | 282 |
| `LosinJus` | 2.2 s | 287 | 294 | 294 | 297 | 300 | 291 | 283 |

### Event 48 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `ouldReti` | 1.9 s | — | — | — | 10 | — | — | — |
| `urfSUp_2` | 1.7 s | — | — | — | 11 | — | — | — |
| `tLookAtT` | 2.2 s | — | — | — | 12 | — | — | — |
| `sIsAPerf` | 2.9 s | — | — | — | 13 | — | — | — |
| `tExactly` | 2.4 s | — | — | — | 14 | — | — | — |
| `chOfGato` | 1.5 s | — | — | — | 15 | — | — | — |

### Event 49 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `reIsEver` | 1.5 s | — | — | — | — | 11 | — | — |
| `sMustBeT` | 2.1 s | — | — | — | — | 12 | — | — |
| `ureIsEer` | 2.3 s | — | — | — | — | 13 | — | — |
| `laceGi_2` | 1.6 s | — | — | — | — | 14 | — | — |
| `eOnThe_2` | 2.1 s | — | — | — | — | 15 | — | — |
| `DegreesI` | 2.3 s | — | — | — | — | 16 | — | — |
| `wHotAint` | 1.8 s | — | — | — | — | 17 | — | — |
| `AGoodPla` | 1.8 s | — | — | — | — | 18 | — | — |
| `tAPowerf` | 2.0 s | — | — | — | — | 19 | — | — |
| `erGrea_4` | 2.1 s | — | — | — | — | 20 | — | — |
| `ThatAUfo` | 1.1 s | — | — | — | — | 21 | — | — |

### Event 50 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `rHaveYou` | 1.8 s | 70 | — | — | — | — | — | — |
| `kSmoky_2` | 1.5 s | 71 | — | — | — | — | — | — |
| `hatAView` | 1.3 s | 72 | — | — | — | — | — | — |
| `ouGett_2` | 2.1 s | 73 | — | — | — | — | — | — |
| `pAnEyeOu` | 1.7 s | 74 | — | — | — | — | — | — |
| `hhh_Moun` | 2.0 s | 75 | — | — | — | — | — | — |
| `reSGoldI` | 2.2 s | 76 | — | — | — | — | — | — |
| `ThatGold` | 0.9 s | 77 | — | — | — | — | — | — |
| `nginTaho` | 2.1 s | 78 | — | — | — | — | — | — |

### Event 51 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `ItSDarkH` | 1.2 s | — | 106 | — | — | — | — | — |
| `BeautyIs` | 2.4 s | — | 107 | — | — | — | — | — |
| `WheelsKe` | 2.1 s | — | 108 | — | — | — | — | — |
| `TheStars` | 1.8 s | — | 109 | — | — | — | — | — |

### Event 52 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `ureIsT_2` | 1.9 s | — | — | — | — | — | 106 | — |
| `atLook_2` | 2.3 s | — | — | — | — | — | 107 | — |
| `tABeauti` | 1.5 s | — | — | — | — | — | 108 | — |

### Event 53 clips

| Name on the disc | Length | GR | MC | SE | BB | BL | MG | JT |
|---|---|---|---|---|---|---|---|---|
| `ook_Corn` | 1.6 s | — | — | 234 | — | — | — | — |
| `reLikeTh` | 2.6 s | — | — | 235 | — | — | — | — |
| `orseIsFa` | 2.9 s | — | — | 236 | — | — | — | — |
| `lHogGrav` | 2.8 s | — | — | 237 | — | — | — | — |
| `EeeIGo_2` | 1.7 s | — | — | 238 | — | — | — | — |
| `SEAGULLS` | 6.9 s | — | — | — | 241 | — | — | — |

## Music

The last stream of each `.AV`, two channels at 14,262 Hz
([FORMATS.md](FORMATS.md#av--streaming-audio-ea-swvr-e)):

| Locale | Name on the disc |
|---|---|
| GR | `dRush_F4` |
| MC | `MC_F2` |
| SE | `SE` |
| BB | `hBlst_F3` |
| BL | `Lands_F1` |
| MG | `MG_NR2_1` |
| JT | `onus2_F1` |
