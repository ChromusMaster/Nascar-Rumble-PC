# Saves: profile, memory card and password

Where NASCAR Rumble keeps what the player did, byte by byte: the profile in
RAM, the file on the memory card and the ten-character password.

Found on 2026-12-31 with Ghidra on the user's executable. The layout and both
sums were checked on two real saves; a save changed for the test, with its
sums worked out again, was loaded by the running game with every changed
value in its place, and the same save with one byte wrong was refused.
Confidence, as in [FORMATS.md](FORMATS.md): **[V]** checked like that, **[E]**
read in the executable, **[H]** not confirmed. No save is in the repository.

## Identifiers

| What | Value |
|---|---|
| File on the card | `BASLUS-01068NASCRMBL` (text at `80011E5C`) |
| Title | the name of the game in wide Shift-JIS letters, made from the text at `80011F74` |
| Size | 1 block (8,192 bytes); the game writes `1DECh` bytes |
| Version | `10h` |
| Icon | 3 pictures of 16×16 with one palette: resource `McIc` 0 of `CW/FEND/FE.TRK` (416 bytes) |

The game uses the card in slot 1. It looks for the file when it starts and
loads it by itself (routine at `80090D98`); later it saves and loads from the
Load and Save screen, and offers to save when something was unlocked or a
record fell. That question comes just before the main menu (or the Showcase)
and has **No** chosen; so has the one whether to write over the save. Whoever
only presses the button to go on keeps the old save **[V]**. `800B7118` is 1 when
there is something to save, then the screen that comes after the question;
`800B8D1A` is the answer (0 No, 1 Yes).

## The file **[V]**

Offsets in the block. The last column is where the game keeps the same data;
`800B7068` is the start of the profile.

| Offset | Size | Content | RAM |
|---|---|---|---|
| `000` | 4 | `SC`, `13h` (three icon pictures), 1 (blocks) | |
| `004` | 28 | title | |
| `060` | 32 | palette of the icon | |
| `080` | 384 | the three pictures | |
| `200` | 2 | version, `10h` | |
| `202` | 11 | player 1: name (up to 8 letters and a zero), `+9` 1 when a name was typed, `+A` a leftover of the record screen | `800B70FC` |
| `20D` | 11 | player 2 | `800B7107` |
| `218` | 1 | 1 when all locale cups were won in Elite | `800B711C` |
| `219` | 36 | **progress**: classes, locales, bonus tracks, cups, vehicles ([TROPHIES.md](TROPHIES.md#progress-v)) | `800B7135` |
| `23D` | 1 | racing class, 0 Kid Play to 3 Elite | `800B7159` |
| `23E` | 1 | power-ups, 0 to 3 | `800B715A` |
| `23F` | 1 | side of the Hall of Champs | `800B715B` |
| `240` | 3 | gauges on the screen: one player; players 1 and 2 of two | `800B715F` |
| `243` | 3 | last choice in Game Options: name, load and save, clear records | `800B715C` |
| `246` | 2 | kind of single race, for one and for two players | `800B7162` |
| `248` | 2 | kind of championship, for one and for two players | `800B7164` |
| `24A` | 4 | Race Options, one player: vehicles, teams, laps, choose opponents | `800B7179` |
| `24E` | 5 | two players: vehicles, teams, Cyber Teams, laps, choose opponents | `800B717D` |
| `253` | 2 | vehicle (roster id) of players 1 and 2 | `800B7182` |
| `255` | 2 | their class, 0 to 2 | `800B7184` |
| `257` | 2 | vehicle of their Cyber Drivers | `800B7186` |
| `259` | 2 | class of those | `800B7188` |
| `25B` | 5 | vehicles of the chosen opponents | `800B718A` |
| `260` | 5 | class of those | `800B718F` |
| `265` | 2 | locale and track chosen last | `800B7194` |
| `268` | 2,016 | **track records** | `800B7198` |
| `A48` | 5 | volumes, 0 to 127: effects, engine, music, voice; then 0 mono, 1 stereo, 2 Dolby | `800B7978` |
| `A4D` | 2 | kind of controller of players 1 and 2 | `800B797D` |
| `A4F` | 2 | controller layout, 0 to 5; from 3 on with manual gears | `800B797F` |
| `A51` | 2 | vibration on | `800B7981` |
| `A53` | 18 | not written: whatever was in memory | |
| `A65` | 2 | row and class shown last in the Hall of Champs | `800B7995` |
| `A68` | 2,688 | **cup records**, one racer | `800B7998` |
| `14E8` | 2,304 | **cup records**, teams | `800B8418` |
| `1DE8` | 2 | sum 1: every byte from `200` to `1DE7` times its position (0, 1, 2…), low 16 bits | |
| `1DEA` | 2 | sum 2: the same bytes added up, low 16 bits | |

What follows up to the end of the block is not part of the save. A save is
taken only with the right version and both sums; a refused one leaves a new
profile. Two-byte and four-byte numbers are little-endian.

### Track records

`268 + 120h × locale + 60h × track`: six records of 16 bytes, the best five
race times and then the best lap.

| Offset | Type | Meaning |
|---|---|---|
| `+0` | 10 bytes | name |
| `+A` | `u16` | best lap of that race, 1/100 s |
| `+C` | `u32` | time of the race, 1/100 s; 0 = empty |

Race times count only in races of 4 laps; the best lap in any race. The Bonus
locale has records too; that is why there are seven locales here and eight
cups below.

### Cup records

One racer: `A68 + 150h × cup + 70h × class`, four records of 28 bytes. Teams:
`14E8 + 120h × cup + 60h × class`, four records of 24 bytes. Cups 0 to 7 as in
[TROPHIES.md](TROPHIES.md#cups); classes 0 to 2.

| One racer | Type | Meaning |
|---|---|---|
| `+00` | `u32` | standard championship: total time, 1/100 s; 0 = empty |
| `+04` | `u32` | Legend championship: total time |
| `+08` | 9 bytes | name, standard |
| `+11` | `u8` | trophy, standard: 0 gold, 1 silver, 2 bronze |
| `+12` | 9 bytes | name, Legend |
| `+1B` | `u8` | trophy, Legend |

| Team | Type | Meaning |
|---|---|---|
| `+00` | `u32` | total time of both |
| `+04` | 9 bytes | name of the first |
| `+0D` | `u8` | trophy |
| `+0E` | 10 bytes | name of the second; `DEh` followed by roster id + 1 stands for a Cyber Driver |

Standard and Legend are two separate lists that share the rows. A time of
9,000,000 means "unknown": the game writes it when progress comes from a
password, and shows a placeholder instead of the time.

### Status codes **[E]**

The Load and Save screen turns the code at `800B8D25` into a menu text
([TEXTS.md](TEXTS.md)):

| Code | Text id | Meaning |
|---|---|---|
| 0, 4 | 2421 | nothing to do |
| 3 | 2421 | behind it the game asks whether to write over the save that is there (2401) **[V]** |
| 1 | 2409 | loading |
| 2 | 2410 | saving |
| −1 | 2407 | looking at the card |
| −2 | 2420 | no room |
| −3 | 2412 | saving failed |
| −4 | 2413 | loading failed (also a wrong version or sum) |
| −5 | 2414 | saved |
| −6 | 2415 | loaded |
| −7 | 2416 | a save is there |
| −8 | 2417 | no save there |
| −9 | 2418 | saving given up |
| −10 | 2419 | loading given up |

`800B8D24` tells about the card itself: 0 none or not ready, 1 ready, −1 not
formatted (2406), −2 being formatted (2408); a failed format shows 2411. No
card at all shows 2405.

## Password **[V]**

Ten characters that hold the progress only: no names, times, records or
options. The game makes them in the routine at `8008F344` and reads them in the
one at `8008FB60`. The layout below was checked on the password screen with
three saves: worked out from the progress, all ten characters were the ones the
game shows.

**Characters.** Each stands for 5 bits. There are two alphabets of 32
characters at `800ABEAC`: positions 1, 3, 5, 7 and 9 use the first, the others
the second, which is the first with its last eight characters moved to the
front. The character's place in its alphabet is the number. Letters and digits
that look alike are left out.

**Bits.** Character 1 gives bits 0 to 4, and so on, 50 in all:

| Bits | Meaning |
|---|---|
| 0–1 | highest class open |
| 2–13 | cups 0 to 5 in that class, two bits each: 0, 1 won, 2 Legend beaten |
| 14–16 | Wild Card Cup won in Rookie, Pro, Elite |
| 17–19 | its Legend beaten in Rookie, Pro, Elite |
| 20–25 | Legends of cups 0 to 5 beaten in the class below |
| 26–30 | check 1 |
| 31 | EA Cup won in Rookie (or the EA Sports Car found) |
| 32–36 | check 2 |
| 37, 38 | EA Cup won in Pro, in Elite |
| 39–47 | bonus vehicles, roster ids 47 to 55 |
| 48–49 | 0 |

**Checks**, over bits 0 to 47 with the two checks as 0, both modulo 32:

- check 1 adds, for bits 0 to 31, the number of the bit when it is 1, and 1
  when it is 0 and the number is even; for bits 32 to 47, 1 when the bit is 1
  or its number is odd;
- check 2 is how many bits are 1.

**What is filled in when reading.** The classes below the highest open one
count as won in all six locale cups; locales and Bonus tracks open follow from
the number of cups ([TROPHIES.md](TROPHIES.md#what-opens-what)); Legends of the
class two below count as beaten. The records of cups won get the player's name
and the unknown time. Records of tracks stay; cup records are erased first.

Eleven fixed passwords, compared first, open bonus vehicles without touching
the rest ([TROPHIES.md](TROPHIES.md#passwords-that-open-vehicles)).

## Save states are something else

The engine can also keep the whole console at one moment
([CONFIG.md](CONFIG.md#save-states)). Such a file is neither a memory card nor a
part of one: it is written by the engine (`src/app/savestate.c`), the game knows
nothing of it, and it holds no card. Opening one leaves the cards in the slots as
they are; the profile in RAM is the one of the state.

| Offset | Content (little-endian) |
|---|---|
| `000`, `004` | `NRSS`, version 1 of this header |
| `008` | fingerprint of the layout of this build (`psx_state_layout`); another one is not opened |
| `010` | time of saving, seconds since 1970 |
| `018`, `01C` | length and CRC32 of the snapshot |
| `020` | CRC32 of the header, this field counted as 0, and the picture |
| `024` | bit 0 saved by itself, bit 1 the picture is 16:9 |
| `028` | SHA-1 of the game's executable, 40 digits |
| `050`, `070` | version of the engine; translation and mods |
| `100` | picture, 160×120, 3 bytes a pixel |
| `E200` | the snapshot, as `--save-state-at` writes it |

Whoever changes the structures a snapshot is made of, or the kernel stubs in the
console's RAM, in a way their sizes do not show raises `ST_VERSION` in
`src/psx/psx.c`.

## Changing a save

The engine's card images (`memcard1.mcd`, 128 KB) are raw cards: the directory
is in the first 8 KB and block 1 starts at `2000h`. Change the bytes, then work
out both sums again. Keep a copy first, and keep your saves to yourself
([LEGAL.md](LEGAL.md)).
