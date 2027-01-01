# Texts and their identifiers

Every text of NASCAR Rumble that has an identifier: the menu texts by number,
the screens that use them, and the messages built into the executable by
address. For translators ([MODS.md](MODS.md#texttxt),
[TRANSLATIONS.md](TRANSLATIONS.md)) and for anyone who follows the game's code.

Found on 2026-12-31 with Ghidra on the user's executable and in the resource
`TxtR` of the disc; screens and lookup checked with this engine's RAM.
Confidence, as in [FORMATS.md](FORMATS.md): **[V]** seen on the running game,
**[E]** read in the executable or on the disc, **[H]** not confirmed.

What stands here is what each text is **for**, in our own words. The texts
themselves are the game's and are not in this repository
([LEGAL.md](LEGAL.md)); `nrtool export-text IMAGE text.txt` writes them from
your own copy, with these numbers.

## How the game finds a text **[V]**

- Resource `TxtR` 0 of `CW/FEND/FE.TRK`, 8,228 bytes: for each text its number
  in decimal digits, a space, the text and a zero byte. It is not sorted by
  need: the game reads it from the start every time.
- The front end keeps its address and its length in the record that
  `800AF950` points to (`+0x1E0`, and `u16` at `+0x1E8`).
- The routine at `80090984` takes a number and gives the address of the text, 0
  when there is none. It is the one the engine replaces for translations.
- Only the menus have these texts. In a race the messages of the executable
  are used ([below](#messages-in-the-executable-e)), some of them with the same
  words: a translation needs both.

The fonts are listed in [TEXTURES.md](TEXTURES.md#fonts-cfnt).

### Codes inside a text **[E]**

| Code | Meaning |
|---|---|
| bytes `0A` to `1F` | colour of what follows, number = byte − 10 |
| `[+NN]`, `[-NN]` at the start | makes the help box that many pixels wider or narrower |
| `*` `~` `#` `@` | the buttons ×, △, □ and ○, where a button is meant |
| `^` `$` | the arrows up/down and left/right, there too |

With a neGcon the bar at the bottom writes the names of its buttons instead: I,
B, II and A. The fonts have no accents, but for the one of the help texts, which has
those of French and German ([TEXTURES.md](TEXTURES.md#fonts-cfnt)); what Portuguese
and Spanish need besides is missing.

### How numbers are given out

A menu row uses its own number for the name, the next ones for its help texts
(one per choice) and, for a row with choices, the following ones for their
names: 200 is a row, 201 and 202 its two help texts, 203 and 204 its two
choices. The rows are tables of 10 bytes in the executable: text number, screen
it opens (−1 none), screen to go back to, number of help texts, button line
(3000 + n), and three bytes of layout.

| Menu | Rows at |
|---|---|
| main menu | `800AB7B4`, 7 rows |
| one player | `800AB7FC`, 5 |
| two players | `800AB830`, 5 |
| race options, one and two players | `800AB864`, 4; `800AB88C`, 5 |
| game options | `800AB8C0`, 6 |
| audio options | `800AB8FC`, 5 |
| memory card | `800AB930`, 3 |
| showcase | `800AB950`, 4 |

## Screens

The first `s16` of the front end's record is the screen, the second the one
before; `+8` is the line the cursor is on. **[V]** for 100, 200, 600, 700, 800,
900, 1100, 1200, 1300, 1400, 1500, 1700, 1800 and 2000; the rest **[E]**. The
routine at `8007A994` calls the one of the screen.

| Screen | Routine | What it is | Texts |
|---|---|---|---|
| 100 | `8007B2AC` | main menu | 100–161, 2800, 2801 |
| 200 | `8007B7FC` | one player, two players | 200–241, 300–341, 2200 |
| 300 | `8007F4A0` | race options | 400–431, 500–541 |
| 400 | `8007BF00` | game options | 600–651, 2300–2303, 2800, 2801 |
| 500 | `8007C540` | audio options | 700–741 |
| 600 | `80088EDC` | showcase of videos | 900–930 |
| 700 | `8007CB6C` | password | 2100–2115 |
| 800 | `8007D32C` | load and save | 800–820, 2400–2421 |
| 900 | `8007DDB4` | Hall of Champs | 142–145, 2602 |
| 1000 | `8007F810` | controller | 2500–2510 |
| 1100 | `80080CBC` | name of the player | 2000–2004 |
| 1200 | `80081A9C` | choice of vehicle | 2900–2904 |
| 1300 | `800838F8` | choice of track or cup | 5000–5083 |
| 1400 | `800855A0` | records of a track | names of tracks |
| 1500 | `80085D90` | results and table of a championship | 2600 |
| 1600 | `8007EA64` | the four best of a cup | 2601, 2605–2607 |
| 1700 | `80087130` | ceremony | 2605–2607 |
| 1800 | `80087FA8` | what was unlocked | 2700–2711 |
| 1900 | `8008A52C` | hints and tips (pictures `TIPS1` to `TIPS3.LSC`) | |
| 2000 | `80089240` | where the menus begin, before the first screen | |

## Menu texts by number **[E]**

"Row" is a line of a menu, "help" the explanation of a row or a choice,
"choice" one of its values.

### 100 to 161: main menu

| Id | What it is |
|---|---|
| 100, 101 | row for one player, help |
| 110, 111 | row for two players, help |
| 120, 121 | row for the racing class, help |
| 122, 123, 124, 125 | choices: Kid Play, Rookie, Pro, Elite |
| 126, 127, 128 | Rookie, Pro, Elite in capitals (Hall of Champs) |
| 130, 131 | row for the amount of power-ups, help |
| 132, 133, 134, 135 | choices: from nothing to the most |
| 140, 141 | row for the Hall of Champs, help |
| 142, 143 | choices: standard, team |
| 144, 145 | titles of the two halls |
| 150, 151 | row for the game options, help |
| 160, 161 | row for the showcase, help |

### 200 to 241: one player

| Id | What it is |
|---|---|
| 200 | row for a single race |
| 201, 202 | help: against all; with a Cyber Driver |
| 203, 204 | choices: standard, Cyber Team |
| 210 | row for the championship |
| 211, 212, 213 | help: against all; with a Cyber Driver; against a Legend |
| 214, 215, 216 | choices: standard, Cyber Team, Legend |
| 220, 221 | row for the time trial, help |
| 230, 231 | row for the showdown, help |
| 240, 241 | row for the race options, help |

### 300 to 341: two players

| Id | What it is |
|---|---|
| 300 | row for a single race |
| 301, 302, 303 | help: against each other; together; each with a Cyber Driver |
| 304, 305, 306 | choices: standard, both in one team, Cyber Teams |
| 310 | row for the championship |
| 311, 312, 313 | help of the same three |
| 314, 315, 316 | choices, the same three |
| 320, 321 | row for the time trial, help |
| 330, 331 | row for the showdown, help |
| 340, 341 | row for the race options, help |

### 400 to 541: race options

| Id | What it is |
|---|---|
| 400, 401 | one player: number of vehicles, help |
| 410, 411 | one player: number of teams, help |
| 420, 421 | one player: laps, help |
| 430, 431 | one player: whether to choose the opponents, help |
| 500, 501 | two players: number of vehicles, help |
| 510, 511 | two players: number of teams, help |
| 520, 521 | two players: number of Cyber Teams, help |
| 530, 531 | two players: laps, help |
| 540, 541 | two players: whether to choose the opponents, help |

Limits (from `800ABEFC`): vehicles 1 to 6 (2 to 6 with two players), teams 1 to
3, Cyber Teams 2 or 3, laps 1 to 8.

### 600 to 651: game options

| Id | What it is |
|---|---|
| 600, 601 | row for the audio options, help |
| 610, 611 | row for the names, help |
| 612, 613 | choices: one player, two players |
| 620, 621 | row for loading and saving, help |
| 622, 623 | choices: memory card, password |
| 630, 631 | row for erasing records, help |
| 632, 633 | choices: of tracks, of cups |
| 640, 641 | row for the controller, help |
| 650, 651 | row for hints and tips, help |

### 700 to 930: audio, memory card, showcase

| Id | What it is |
|---|---|
| 700, 701 | volume of the effects, help |
| 702, 703, 704 | choices of 740: mono, stereo, Dolby |
| 710, 711 | volume of the engines, help |
| 720, 721 | volume of the music, help |
| 730, 731 | volume of the narrator, help |
| 740, 741 | kind of sound, help |
| 800, 810, 820 | rows: load, save, leave |
| 830 | go on; no routine asks for it by number |
| 900, 910, 920, 930 | showcase: two product films (`PROD1`, `PROD2`), credits, and the film for the Grand Champion, which appears once it is earned |

### 2000 to 2303: names, password, warnings

| Id | What it is |
|---|---|
| 2000 | asks for a name |
| 2001 | the same, for a championship |
| 2002, 2003, 2004 | the player set a record: of the race, of the lap, of both |
| 2100 | the password is wrong |
| 2101 | asks before a password replaces the progress |
| 2102 | the password is not complete |
| 2103 | label before the password of the moment |
| 2104 | title of the password screen |
| 2105 to 2115 | the eleven fixed passwords: **not texts to translate** ([TROPHIES.md](TROPHIES.md#passwords-that-open-vehicles)) |
| 2200 | Kid Play has no championship |
| 2300, 2301 | ask before the records of tracks, of cups are erased |
| 2302, 2303 | they were erased |

### 2400 to 2510: memory card and controller

| Id | What it is |
|---|---|
| 2400 | asks whether to format the card |
| 2401 | asks whether to write over the save |
| 2402 | asks before loading replaces what is in memory |
| 2403 | warns not to take the card out |
| 2404 | title of the box with the state of the card |
| 2405 | no card |
| 2406 | card not formatted |
| 2407 | looking at the card |
| 2408, 2409, 2410 | formatting, loading, saving |
| 2411, 2412, 2413 | formatting, saving, loading failed |
| 2414, 2415 | saved, loaded |
| 2416, 2417 | a save was found, was not found |
| 2418, 2419 | saving, loading given up |
| 2420 | card full |
| 2421 | nothing to do |
| 2500, 2501 | which button of controller 2 to press to set it up: normal controller, neGcon |
| 2502 | asks about vibration |
| 2503 | asks whether the controller is a steering wheel |
| 2504, 2505 | how to calibrate a neGcon, a wheel |
| 2506 | no layout |
| 2507, 2508 | titles: layout, calibration |
| 2509, 2510 | automatic, manual gears |

### 2600 to 2904: championships, trophies, unlocked things

| Id | What it is |
|---|---|
| 2600 | asks before a championship is left |
| 2601 | word added to the name of a cup |
| 2602 | mark of a Legend's record |
| 2603 | name when none is known |
| 2604 | name of an empty record |
| 2605, 2606, 2607 | gold, silver, bronze |
| 2700 | congratulations, title |
| 2701 | the next racing class is open |
| 2702 | what comes with it |
| 2703, 2704 | a locale is open: words before and after its name |
| 2705 | a Bonus track is open |
| 2706 | the Legend of the locale can be challenged |
| 2707 | the Legend's vehicle is open |
| 2708 | a bonus vehicle is open |
| 2709, 2710 | the Fast Track was earned; label of the time |
| 2711 | a cup can now be raced (class and name follow) |
| 2800, 2801 | a controller is missing: for one player, for two |
| 2900, 2901 | short for automatic and manual gears |
| 2902, 2903 | choosing a team mate, an opponent |
| 2904 | waiting for the other player |

### 3000 to 3030: the line of buttons

The strip at the bottom of a screen, one text for each set of buttons. The game
copies their addresses to `800B6E78`, in order.

| Id | Actions it lists |
|---|---|
| 3000 | advance, choose |
| 3001 | choose, change a setting |
| 3002 | advance, choose, change a choice |
| 3003 | back |
| 3004 | back, select, move in four directions |
| 3005 | back, advance |
| 3006 | back, advance, choose |
| 3007 | back, choose, change a setting |
| 3008 | back, advance, choose, change a choice |
| 3009 | advance |
| 3010 | advance, switch the information, end the championship |
| 3011 | back, records of the cup, change cup, change level |
| 3012 | back, change layout, gears |
| 3013, 3014, 3015 | vibration; calibrate; both |
| 3016 | select, move in four directions |
| 3017 | choice of vehicle: back, advance, vehicle, class, group before and after, gears |
| 3018 | the same without gears |
| 3019 | leave out the rest |
| 3020 | back, advance, change cup |
| 3021 | back, advance, change locale, change track, times |
| 3022, 3023 | back, see the Legend's records, the standard ones |
| 3024, 3025 | back, choose, load; save |
| 3026, 3027 | back, play the film; the same with "back" to the main menu |
| 3028 | select, cancel, change |
| 3029 | how to leave |
| 3030 | done, go on |

### 4000 to 4007: general

| Id | What it is |
|---|---|
| 4000, 4001 | default names of players 1 and 2 |
| 4002, 4003 | no controller, a controller the game cannot use, in a port (its number follows) |
| 4004 | asks whether to save |
| 4005, 4006, 4007 | yes, no, all right |

### 5000 to 5083: locales, tracks and cups

`5000 + 10 × locale` is the name of the locale, `+1` to `+3` its tracks. The
names are in [TRACKS.md](TRACKS.md#two-numbers-locale-and-track-v).

| Id | What it is |
|---|---|
| 5000–5003 | Gold Rush and its tracks |
| 5010–5013 | Metropolis |
| 5020–5023 | Southern Exposure |
| 5030–5033 | Beach Blast |
| 5040–5043 | Bad Lands |
| 5050–5053 | Mardi Gras |
| 5060–5063 | Bonus |
| 5070–5073 | Wild Card Cup; the three stand for tracks not known yet |
| 5080–5083 | EA Cup; the three are dashes |

## Messages in the executable **[E]**

They have no number: the code points to their address. The part `[exe]` of a
translation finds them by their words, and the new text must not be longer
([MODS.md](MODS.md#texttxt)).

| Addresses | What they are |
|---|---|
| `800105E4`–`800108E0`, `800AF158`–`800AF174` | the 56 names of the roster ([VEHICLES.md](VEHICLES.md)) |
| `800108EC`–`80010950` | pause menu, audio page: leave, kind of sound, volume of voice, music, engines, effects |
| `80010968` | the password is right |
| `80010978`–`80010A34` | pause menu: leave the race, start the replay or the race again; each as a row and as a question with "no" or "yes" marked |
| `80010A44`, `80010A60`, `80010A7C`, `80010A90` | pause menu: gauges, camera, audio page, go on |
| `80010A9C`, `80010AA8`, `800AF1AC`, `800AF1B4`, `800AF1BC` | cameras: standard (also a choice of the gauges), close behind, the one of a replay, behind, bumper |
| `80010AB8`, `80010AC8` | titles of the pause in a replay and in a race |
| `80010AD4`, `80010AE0`, `80010AF8` | the buttons of the pause menu (the last two: neGcon, normal controller) |
| `80010B10`, `80010B20` | no controller, a controller that cannot be used |
| `80010B34`, `80010B48`, `80010B5C` | the replay stops: not enough memory to go on; any key |
| `80010B74`, `80010B8C`, `80010BA8` | out of time: the player is disqualified (three lines) |
| `80010BC0`–`80010C5C` | leave the replay, the championship, the race: a row and two questions each |
| `80010C74`–`80010CE0` | table of results: title, class, amount of power-ups, best lap, one line per racer, times, still racing |
| `80010CF4` | number of a team |
| `80010D00`, `80010D0C` | button to select (neGcon, normal controller) |
| `80010D18`, `80010D24` | after the race: see the replay, leave |
| `80010D30`, `80010D40` | the question after a row, with "no" or "yes" marked |
| `80011204` | slow down (a storm, twister or freeze is near) |
| `80011214`, `80011224`, `80011234` | warnings: a storm, a twister, a freeze ahead |
| `80011244`, `80011250` | wrong way; race over |
| `80011260`, `800AF2C8`–`800AF2E8` | on the road: laps, start signal, labels of the times |
| `80011284`–`800112B0` | power of a computer's car and distances: for the makers, not for the player **[H]** |
| `80011D84`–`80011E34`, `800AF368`–`800AF380` | what each button does, for the controller screen |
| `80011F1C` | stands for a time that is not known |
| `800AF124` | nothing here |
| `800AF194`–`800AF1A4` | mono, stereo, Dolby |
| `800AF1C4`, `800AF1C8` | gauges: none, all (the third is the standard one) |
| `800AF1D4`–`800AF210` | results: class, its names, the amounts of power-ups, total |
| `800AF28C`–`800AF2B0` | over a replay; "press this button to use it", in pieces |

Identifiers that are not for the screen: names of files and folders
(`80010DF0`, `80011D5C`–`80011F68`, `800AF35C`, `800AF398`–`800AF464`:
[TRACKS.md](TRACKS.md)), the name of the save (`80011E5C`:
[SAVES.md](SAVES.md)), and the messages of Sony's libraries (`800121C0` to
`80012B10`), which a player never sees.
