# Cups, trophies and what they unlock

Every identifier behind the cups of NASCAR Rumble: the eight cups, their
trophies and models, the points, and exactly what opens a class, a locale, a
bonus track, a Legend and a bonus vehicle. The game has no list of
achievements; everything below is kept in 36 bytes of progress and in the
tables of cup records ([SAVES.md](SAVES.md)).

Found on 2026-12-31 with Ghidra on the user's executable; the rules were
compared with two real saves and with saves changed for the test and loaded
by the running game. Confidence, as in [FORMATS.md](FORMATS.md): **[V]** seen
on the running game or in the saves, **[E]** read in the executable, **[H]**
not confirmed.

## Cups

| Cup | Menu row | Name | Races | Which tracks |
|---|---|---|---|---|
| 0 | 0 | Gold Rush | 3 | the three of the locale, in order |
| 1 | 1 | Metropolis | 3 | the same |
| 2 | 2 | Southern Exposure | 3 | the same |
| 3 | 3 | Beach Blast | 3 | the same |
| 4 | 4 | Bad Lands | 3 | the same |
| 5 | 5 | Mardi Gras | 3 | the same |
| 6 | 7 | Wild Card Cup | 3 | three different locales drawn at random among the open ones: race 1 on a first track, race 2 on a second, race 3 on a third |
| 7 | 8 | EA Cup | 6 | the six locales in order, always the track of the class: first in Rookie, second in Pro, third in Elite |

**Cup** is the number in the progress and record tables; **menu row** the
number in the selection screen, where 6 is the Bonus locale, which has no cup
(names: text ids `5000 + 10 × row`, [TEXTS.md](TEXTS.md)).

Each cup is run once per racing class and keeps three separate results:
standard, with a team, and against a Legend (not for the EA Cup). Kid Play has
no championships.

**Points** (`800AF468`): 10, 8, 6, 4, 2, 1 for places 1 to 6. A tie goes to
the shorter total time. Teams add the points of their two racers. The table of
a championship is `800B7068 + 0x18 × k` for racer k: `+4` place in the race,
`+8` time, `+0xC` best lap, `+0x10` points, `+0x14` total time; times in 1/100 s
**[V]**. While a race is over but its table was not shown yet, `+4` is the place
from 1 on and the points are still those before it; the table adds them, and
between two races the racers are sorted by it. After the last race they keep
their order and `+4` is the place in the championship, from 0 on.

## Trophies **[V]**

The place in the final table is the trophy: **0 gold, 1 silver, 2 bronze**
(names: text ids 2605, 2606, 2607). From fourth on there is no record. The
best four results of each cup, class and kind are kept, by trophy first and
time second; the first of them is the one on show, and only a **gold** there
counts as a cup won.

The models are `Cobj` resources of `CW/FEND/FE.TRK`:

| `Cobj` | Where |
|---|---|
| 5, 6, 7 | gold, silver, bronze: ceremony and records of a cup |
| 8, 9, 10 | the same three for a Legend championship: ceremony |
| 11, 12, 13 | gold, silver, bronze in the Hall of Champs (smaller) |
| 14, 15, 16 | the three Legend trophies in the Hall of Champs |

The Hall of Champs has two sides (`800B715B`: 0 standard and Legend, 1 teams).
What it shows last is saved: `800B7995` menu row, `800B7996` class.

Screens: final table 1500, ceremony 1700, what was unlocked 1800, hall 900,
the four results of a cup 1600 ([TEXTS.md](TEXTS.md#screens)).

## Progress **[V]**

36 bytes at `800B7135`, saved as they are:

| Address | Meaning |
|---|---|
| `800B7135` | highest class open: 0 Rookie, 1 Pro, 2 Elite |
| `800B7136` | locales open besides the first four: 0, 1 (Bad Lands), 2 (and Mardi Gras) |
| `800B7137` to `800B7139` | Bonus tracks open: Velodrome, Road to Ruin, Circus Minimus |
| `800B713A + 3 × cup + class` | cups 0 to 6 in each class: 0 not won, 1 won (gold), 2 its Legend beaten too |
| `800B714F` to `800B7158` | bonus vehicles found, roster ids 46 to 55 in order |

`800B711C` is 1 once every cup of a locale was won in Elite. The EA Cup has no
byte of its own: its records say whether it was won.

## What opens what

The work is done after a championship, and after any race for the vehicles
found (routine at `80091AE0`); the screen 1800 then shows one message per
thing opened (text ids 2700 to 2711). In Kid Play nothing opens.

| Opens | Condition | |
|---|---|---|
| Pro | the six locale cups won in Rookie, or the Fast Track (below) | [V] |
| Elite | the six locale cups won in Pro | [V] |
| Bad Lands | two locale cups won in one class | [V] |
| Mardi Gras | four locale cups won in one class | [V] |
| Velodrome | one locale cup won | [V] |
| Road to Ruin | three locale cups won in one class | [V] |
| Circus Minimus | five locale cups won in one class | [V] |
| Legend championship of a cup | that cup won in that class | [V] |
| Legend as a vehicle | the Legend championship won in that class; it opens the lower classes too | [E] |
| EA Cup of a class | the six locale cups won in that class | [V] |
| Grand Champion video (Showcase) | the six locale cups won in Elite; the game then goes to the Showcase by itself, with the new video chosen | [V] |
| EA Sports Car | the EA Cup won in any class | [V] |
| the other bonus vehicles | found on a track (below) | [V] |

"Won" counts a gold alone, with a Cyber Driver or as a pair. The Wild Card Cup
is always open and is not one of the six. Bonus tracks can be raced alone, not
in a championship.

The two real saves agree with the table: two Rookie cups had opened Bad Lands
and the Velodrome, three also Road to Ruin. On 2026-12-31 the whole way was
played on the running game, from an empty profile to the last cup of Elite, and
after every cup the 36 bytes were exactly those of the table
([STATUS.md](STATUS.md#game-modes)); `nrtests` repeats the six cups of Rookie
and the ends of Pro and Elite.

### Fast Track

In the **Rookie** championship of a locale, a total time under this limit opens
Pro, all locales and the three Bonus tracks at once, as long as Pro is still
closed. It counts for a player who gets a trophy in a championship without teams,
alone or with a second player (**[V]** for the first place, **[E]** for the
others). Six numbers at `800ABE64`,
in 1/100 s:

| Cup | Total time under |
|---|---|
| Gold Rush | 16:55.00 |
| Metropolis | 17:30.00 |
| Southern Exposure | 16:30.00 |
| Beach Blast | 16:00.00 |
| Bad Lands | 13:40.00 |
| Mardi Gras | 16:00.00 |

### Legends

Winning a cup in a class opens the championship against its Legend, who joins
the field:

| Cup | Legend | Roster id |
|---|---|---|
| Gold Rush | Alan Kulwicki | 39 |
| Metropolis | Cale Yarborough | 40 |
| Southern Exposure | David Pearson | 41 |
| Beach Blast | Bobby Allison | 42 |
| Bad Lands | Davey Allison | 43 |
| Mardi Gras | Richard Petty | 44 |
| Wild Card Cup | Benny Parsons | 45 |

So roster id = 39 + cup.

### Bonus vehicles

| Roster id | Vehicle | Where |
|---|---|---|
| 46 | EA Sports Car | win the EA Cup |
| 47 | Loader | Golden Rule, from Rookie |
| 48 | Sprint | Dog Tired, from Rookie |
| 49 | Jet Car | Stoney Creek, from Pro |
| 50 | Tow Truck | Ship Shape, from Rookie |
| 51 | Chicken Truck | Fowl Play, from Rookie |
| 52 | RV | Rip Tide, from Rookie |
| 53 | Golf Cart | Big Easy, from Pro |
| 54 | Hot Rod | Night Flight, from Pro |
| 55 | Road Captain | Hog Hollow, from Pro |

The nine on the tracks stand somewhere on them until they are found; how the
track does that is in [TRACKS.md](TRACKS.md#the-nine-hidden-vehicles). During
the race they are bits of variable 19 of `800AF744` (`+0x4C`); a table of ten
bytes at `800ABEEC` turns bit into roster id (47 to 55, then 46).

### Passwords that open vehicles

Eleven fixed passwords of ten characters are ordinary menu texts, ids 2105 to
2115 of `FE.TRK`. They are not written here (they are texts of the game); your
own copy shows them with `nrtool export-text`. What each does **[E]**:

| Text id | Opens |
|---|---|
| 2105 | EA Sports Car |
| 2106 | Loader |
| 2107 | Sprint |
| 2108 | Jet Car |
| 2109 | Tow Truck |
| 2110 | Chicken Truck |
| 2111 | RV |
| 2112 | Golf Cart |
| 2113 | Hot Rod |
| 2114 | Road Captain |
| 2115 | all ten |

They are compared before the password is read as progress, so they keep the
rest of the game as it is. A translation that changes these ids changes the
passwords.
