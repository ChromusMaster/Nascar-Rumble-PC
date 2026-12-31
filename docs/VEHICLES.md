# Vehicles

Every identifier the game uses for its 56 vehicles: the roster number, the
model, the resources on the disc, the handling and the engine sound, and
the record a race keeps of each racer. When each vehicle can be used is in
[TROPHIES.md](TROPHIES.md).

Found on 2026-12-31 with Ghidra on the user's executable (all 1,594
functions read back as pseudo-code, kept outside the repository) and
compared with the disc's files and with this engine's RAM (`--ram-at`).
Confidence, as in [FORMATS.md](FORMATS.md): **[V]** seen on the running
game, **[E]** read in the executable or in every file concerned, **[H]**
not confirmed. No code and no file of the game is here.

## The four numbers of a vehicle

| Number | Range | Where it is used |
|---|---|---|
| **roster id** | 0 to 55 | menus, opponents, saves, passwords, results: "which vehicle" |
| **model** | 0 to 56 | the bodywork and paint; the roster gives it (35 is on the disc but in no roster record) |
| **class** | 0 Rookie, 1 Pro, 2 Elite | each model exists three times, one per racing class |
| **group** | 0 to 170 | `model × 3 + class`: the block of the disc that is loaded |

The class is not only a level of difficulty: every class has its own body
(the meshes differ in all 57 models, with more bodywork from class to class)
and its own handling. The menu's racing class (`800B7159`) counts from Kid
Play: 0 Kid Play, 1 Rookie, 2 Pro, 3 Elite.

## Roster **[V]**

56 records of 12 bytes at `800AA5EC` (file offset `9ADEC` of `SLUS_010.68`):

| Offset | Type | Meaning |
|---|---|---|
| `+0` | `u32` | pointer to the name |
| `+4` | `u16` | number painted on the vehicle |
| `+6` | `u8` | model |
| `+7` | `u8` | rating of the computer's driver (below) |
| `+8` | `u8` | how readily the computer's driver blocks a player who comes from behind; 63 for everybody when the power-ups are at their highest level |
| `+9` | 3 bytes | 0 |

`nrtool cars IMAGE` lists them from your own disc. (Until 2026-12-31 it and
these documents gave 32 records from `800AA700`: that is record 23, so the
first 23 drivers and the last vehicle were missing.)

"Resources" are the ids of `Cpag` and `Ceng`; "groups" the blocks of
`GLBLDATA.PSX` and `FE.TRK` (both below).

### Cup cars (0 to 32)

| Id | Record | Name | No. | Model | Resources (Rookie, Pro, Elite) | Groups | Rating | Blocking |
|---|---|---|---|---|---|---|---|---|
| 0 | `800AA5EC` | Steve Park | 1 | 0 | 10100, 10110, 10120 | 0, 1, 2 | 30 | 20 |
| 1 | `800AA5F8` | Rusty Wallace | 2 | 1 | 10200, 10210, 10220 | 3, 4, 5 | 40 | 30 |
| 2 | `800AA604` | Dale Earnhardt | 3 | 2 | 10300, 10310, 10320 | 6, 7, 8 | 45 | 60 |
| 3 | `800AA610` | Bobby Hamilton | 4 | 3 | 10400, 10410, 10420 | 9, 10, 11 | 30 | 10 |
| 4 | `800AA61C` | Terry Labonte | 5 | 4 | 10500, 10510, 10520 | 12, 13, 14 | 40 | 30 |
| 5 | `800AA628` | Mark Martin | 6 | 5 | 10600, 10610, 10620 | 15, 16, 17 | 52 | 20 |
| 6 | `800AA634` | Michael Waltrip | 7 | 6 | 10700, 10710, 10720 | 18, 19, 20 | 25 | 30 |
| 7 | `800AA640` | Dale Earnhardt Jr. | 8 | 7 | 10800, 10810, 10820 | 21, 22, 23 | 35 | 30 |
| 8 | `800AA64C` | Ricky Rudd | 10 | 8 | 10900, 10910, 10920 | 24, 25, 26 | 25 | 20 |
| 9 | `800AA658` | Jeremy Mayfield | 12 | 9 | 11000, 11010, 11020 | 27, 28, 29 | 35 | 20 |
| 10 | `800AA664` | Kevin LePage | 16 | 10 | 11100, 11110, 11120 | 30, 31, 32 | 25 | 10 |
| 11 | `800AA670` | Bobby Labonte | 18 | 11 | 11200, 11210, 11220 | 33, 34, 35 | 51 | 30 |
| 12 | `800AA67C` | Tony Stewart | 20 | 12 | 11300, 11310, 11320 | 36, 37, 38 | 51 | 20 |
| 13 | `800AA688` | Ward Burton | 22 | 13 | 11400, 11410, 11420 | 39, 40, 41 | 45 | 20 |
| 14 | `800AA694` | Jeff Gordon | 24 | 14 | 11500, 11510, 11520 | 42, 43, 44 | 52 | 20 |
| 15 | `800AA6A0` | Wally Dallenbach | 25 | 15 | 11600, 11610, 11620 | 45, 46, 47 | 40 | 10 |
| 16 | `800AA6AC` | Johnny Benson | 26 | 16 | 11700, 11710, 11720 | 48, 49, 50 | 30 | 10 |
| 17 | `800AA6B8` | Kenny Irwin Jr. | 28 | 17 | 11800, 11810, 11820 | 51, 52, 53 | 30 | 10 |
| 18 | `800AA6C4` | Mike Skinner | 31 | 18 | 11900, 11910, 11920 | 54, 55, 56 | 40 | 10 |
| 19 | `800AA6D0` | Ken Schrader | 33 | 19 | 12000, 12010, 12020 | 57, 58, 59 | 35 | 10 |
| 20 | `800AA6DC` | Ernie Irvan | 36 | 20 | 12100, 12110, 12120 | 60, 61, 62 | 25 | 10 |
| 21 | `800AA6E8` | Sterling Marlin | 40 | 21 | 12200, 12210, 12220 | 63, 64, 65 | 35 | 10 |
| 22 | `800AA6F4` | Joe Nemechek | 42 | 22 | 12300, 12310, 12320 | 66, 67, 68 | 25 | 20 |
| 23 | `800AA700` | John Andretti | 43 | 23 | 12400, 12410, 12420 | 69, 70, 71 | 35 | 10 |
| 24 | `800AA70C` | Kyle Petty | 44 | 24 | 12500, 12510, 12520 | 72, 73, 74 | 25 | 10 |
| 25 | `800AA718` | Adam Petty | 45 | 25 | 12600, 12610, 12620 | 75, 76, 77 | 20 | 10 |
| 26 | `800AA724` | Kenny Wallace | 55 | 26 | 12700, 12710, 12720 | 78, 79, 80 | 32 | 20 |
| 27 | `800AA730` | Geoff Bodine | 60 | 27 | 12800, 12810, 12820 | 81, 82, 83 | 30 | 20 |
| 28 | `800AA73C` | Darrell Waltrip | 66 | 28 | 12900, 12910, 12920 | 84, 85, 86 | 25 | 30 |
| 29 | `800AA748` | Dale Jarrett | 88 | 29 | 13000, 13010, 13020 | 87, 88, 89 | 54 | 20 |
| 30 | `800AA754` | Bill Elliott | 94 | 30 | 13100, 13110, 13120 | 90, 91, 92 | 30 | 20 |
| 31 | `800AA760` | Chad Little | 97 | 31 | 13200, 13210, 13220 | 93, 94, 95 | 20 | 10 |
| 32 | `800AA76C` | Jeff Burton | 99 | 32 | 13300, 13310, 13320 | 96, 97, 98 | 48 | 20 |

### Trucks (33 to 38)

| Id | Record | Name | No. | Model | Resources (Rookie, Pro, Elite) | Groups | Rating | Blocking |
|---|---|---|---|---|---|---|---|---|
| 33 | `800AA778` | Mike Wallace | 2 | 37 | 13800, 13810, 13820 | 111, 112, 113 | 30 | 10 |
| 34 | `800AA784` | Rick Carelli | 6 | 38 | 13900, 13910, 13920 | 114, 115, 116 | 50 | 20 |
| 35 | `800AA790` | Ron Hornaday | 16 | 34 | 13500, 13510, 13520 | 102, 103, 104 | 45 | 10 |
| 36 | `800AA79C` | Jack Sprague | 24 | 33 | 13400, 13410, 13420 | 99, 100, 101 | 40 | 10 |
| 37 | `800AA7A8` | Scott Hansen | 52 | 39 | 14000, 14010, 14020 | 117, 118, 119 | 48 | 30 |
| 38 | `800AA7B4` | Stacy Compton | 86 | 36 | 13700, 13710, 13720 | 108, 109, 110 | 30 | 10 |

### Legends (39 to 45)

Each belongs to one cup ([TROPHIES.md](TROPHIES.md#legends)).

| Id | Record | Name | No. | Model | Resources (Rookie, Pro, Elite) | Groups | Rating | Blocking |
|---|---|---|---|---|---|---|---|---|
| 39 | `800AA7C0` | Alan Kulwicki | 7 | 40 | 14100, 14110, 14120 | 120, 121, 122 | 57 | 20 |
| 40 | `800AA7CC` | Cale Yarborough | 11 | 43 | 14400, 14410, 14420 | 129, 130, 131 | 62 | 30 |
| 41 | `800AA7D8` | David Pearson | 17 | 45 | 14600, 14610, 14620 | 135, 136, 137 | 61 | 20 |
| 42 | `800AA7E4` | Bobby Allison | 22 | 42 | 14300, 14310, 14320 | 126, 127, 128 | 58 | 30 |
| 43 | `800AA7F0` | Davey Allison | 28 | 44 | 14500, 14510, 14520 | 132, 133, 134 | 59 | 30 |
| 44 | `800AA7FC` | Richard Petty | 43 | 46 | 14700, 14710, 14720 | 138, 139, 140 | 63 | 40 |
| 45 | `800AA808` | Benny Parsons | 72 | 41 | 14200, 14210, 14220 | 123, 124, 125 | 60 | 20 |

### Bonus vehicles (46 to 55)

| Id | Record | Name | No. | Model | Resources (Rookie, Pro, Elite) | Groups | Rating | Blocking |
|---|---|---|---|---|---|---|---|---|
| 46 | `800AA814` | EA Sports Car | 153 | 56 | 15700, 15710, 15720 | 168, 169, 170 | 58 | 45 |
| 47 | `800AA820` | Loader | 198 | 48 | 14900, 14910, 14920 | 144, 145, 146 | 10 | 50 |
| 48 | `800AA82C` | Sprint | 209 | 47 | 14800, 14810, 14820 | 141, 142, 143 | 35 | 10 |
| 49 | `800AA838` | Jet Car | 299 | 49 | 15000, 15010, 15020 | 147, 148, 149 | 25 | 10 |
| 50 | `800AA844` | Tow Truck | 357 | 50 | 15100, 15110, 15120 | 150, 151, 152 | 20 | 60 |
| 51 | `800AA850` | Chicken Truck | 455 | 51 | 15200, 15210, 15220 | 153, 154, 155 | 20 | 20 |
| 52 | `800AA85C` | RV | 528 | 52 | 15300, 15310, 15320 | 156, 157, 158 | 20 | 30 |
| 53 | `800AA868` | Golf Cart | 574 | 53 | 15400, 15410, 15420 | 159, 160, 161 | 30 | 40 |
| 54 | `800AA874` | Hot Rod | 609 | 54 | 15500, 15510, 15520 | 162, 163, 164 | 40 | 45 |
| 55 | `800AA880` | Road Captain | 707 | 55 | 15600, 15610, 15620 | 165, 166, 167 | 55 | 45 |

### Model 35: the lost truck, number 3 **[E]**

Model 35 (resources 13600, 13610 and 13620, groups 105 to 107) is complete
on the disc, in the race file and in the front end: a truck with the number 3
in a dark paint, with its own pictures for the menus. No roster record names
it, so the game cannot show it. The same paint page is used for its three
classes, the only model where that happens.

NR Engine can bring it back: `game.lost_truck` (launcher: Advanced, "Lost
truck") puts it in the place of one of the six trucks, in the menus and in
races **[V]**. The original has no place for a 57th vehicle: nothing is free
after the table, and its menus and saves count to 56. Making it one of its own
in the engine is planned ([STATUS.md](STATUS.md#5-pending-next-steps), item 11).

**The driver.** The disc gives no name for this truck, and none can be read on
its paint. The engine calls it **Jay Sauter**: that is this project's
identification, not something found in the game **[H]**. What it rests on: the
number 3 and the words "Goodwrench Service" on the paint, and the season. Jay
Sauter drove the number 3 Chevrolet Silverado of Richard Childress Racing, with
that sponsor, in the NASCAR Craftsman Truck Series from 1997 to 1999
([1999 season](https://en.wikipedia.org/wiki/1999_NASCAR_Craftsman_Truck_Series)),
and the game came out in 2000. Until 2026-12-31 the engine showed the
placeholder "Lost Truck".

#### Why it may be hidden **[H]**

No document that explains it was found. What is known:

| Fact | Where from |
|---|---|
| On 21 August 1999 the press reported that 1999 was the last season of GM Goodwrench with that truck, and that the team was putting its trucks behind its Cup and Busch cars | [Jayski, August 1999](https://www.jayski.com/jayski-archives/august-1999-craftsman-truck-series-archive/) |
| The game came out on 3 February 2000, for a season in which that truck and sponsor were no longer together | [Wikipedia](https://en.wikipedia.org/wiki/NASCAR_Rumble) |
| The file with the models of the races, this truck included, is dated 22 December 1999; the executable, whose roster leaves it out, 29 December 1999, the day the disc was made | dates of the disc **[V]** |
| It has number 35 in the middle of the trucks (33 to 39): nothing was renumbered when it left the roster | the disc **[V]** |
| Its paint is the same for the three classes, where the other six trucks have one for each, and it says "Goodwrench Service" where Dale Earnhardt's car says "Goodwrench Service Plus" | the disc **[V]** |

What may have happened, from the likeliest to the least likely:

1. **It was taken out late, by its line in the roster only.** It explains why
   everything else is still on the disc: the dates and the numbers fit.
2. **The sponsor was leaving.** A reason for number 1: the game would have
   sold a truck that was not going to race.
3. **There was no agreement with the driver or the team.** Nothing on the disc
   speaks for it or against it. The sponsor's name by itself was no obstacle:
   it is on Earnhardt's car.
4. **Its art was never finished.** The one paint for three classes points that
   way; it may as well be a consequence of numbers 1 to 3.
5. **The trucks were limited to six.** Nothing in the game asks for six, and
   there are seven legends.

That it can be driven in Rookie, Pro and Elite says nothing about how far it
had got: the three bodies are shared by all seven trucks.

## Resources on the disc **[E]**

`GLBLDATA.PSX` (races) and `CW/FEND/FE.TRK` (menus) hold the 171 groups one
after the other, in the order of the group number, each between the markers
`rscB` and `rscE`: 73,728 bytes per group in `GLBLDATA.PSX`, 98,304 in
`FE.TRK`. Their `Ctos` table gives the offset of each.

The id of a resource is

```
10000 + 100 × (model + 1) + 10 × class + part
```

| Type | Part | Content |
|---|---|---|
| `Cpag` | 0 | texture page (paint) |
| `Ceng` | 0 | engine sound; the same for the three classes of a truck, a legend and eight of the bonus vehicles |
| `Cobj` | 1 to 4 | the model at four levels of detail, 1 the finest (5,100 to 9,700 bytes) and 4 the farthest (490 to 2,500); `FE.TRK` has part 1 only |

All cup cars and the EA Sports Car share one set of shapes; so do the seven
trucks, and the seven legends. Only the paint tells them apart: a model of an
[asset pack](MODS.md#asset-packs) replaces the whole family.

`Cobj` 20001 to 20009 of `GLBLDATA.PSX` are not vehicles (nine small shared
models).

## Handling **[E]**

The game does not have 56 cars to drive but 13, three classes each. The
handling type comes from the roster id:

| Type | Vehicles |
|---|---|
| 0 | cup cars, 0 to 32 |
| 1 | trucks, 33 to 38 |
| 2 | legends, 39 to 45 |
| 3 to 12 | one per bonus vehicle, 46 to 55 in order |

- `800AB3B8` and `800AB3E0`: two tables of 13 × 3 bytes, the parameter set of
  each type and class (39 sets; the EA Sports Car has the numbers of a cup car);
- `800AB05C`: 39 records of 10 bytes, engine and gears. Byte 0 is the top
  speed in mph: 158 to 162 in Rookie, 168 to 172 in Pro, 178 to 182 in Elite.
  A cup car in Rookie reads 160 and the speedometer stops at 160 **[V]**;
- `800AB1E4`: 39 records of 12 bytes, the body. `+0` weight (3,400 for all),
  `+3` extra height, `+6` how far the wheels turn (150 to 200, 80 for the Jet
  Car), the rest springs and dampers.

What the game does with them is in [NATIVE.md](NATIVE.md) ("The cars").

The engine sound bank is one number per type and class, 13 × 3 bytes at
`800AAB00`. Here the type follows the **model** (0 to 32 cup cars, 33 to 39
trucks, 40 to 46 legends, 47 to 56 one each): cup cars, the Road Captain and
the EA Sports Car change bank from class to class (1, 2, 3); trucks use 4,
legends 5, the rest of the bonus vehicles 3 to 9.

## Racers of a race **[V]**

`800B0E40` holds the number of racers (up to 6). Racer k (0 to 5) has 8 bytes
from `800B0E41 + 8 × k`:

| Offset | Meaning |
|---|---|
| `+0` | who drives: 0 player 1, 1 player 2, 255 the computer |
| `+1` | roster id |
| `+2` | class of the vehicle, 0 to 2 |
| `+3` | team (0 to 5; in team races two racers share a number) |
| `+4` | level of the computer's driver, 0 to 3: the racing class, and one less for a third of the field |
| `+5` | group (`model × 3 + class`) |
| `+6` | slot of the loaded vehicle, 0 = player 1 |
| `+7` | bit 0: the rival (below) |

The race object of racer k has the number `1000 + k` at `+0x1C`
([RAM_MAP.md](RAM_MAP.md#race-objects-cars-v)). Checked in five races (four
tracks, one with two players): every group in RAM was the one worked out from
the roster, and the players' vehicles were those on the screen.

**How the computer's vehicles are chosen** **[E]**: at random among the
vehicles that are unlocked, never two alike, at most one from each of the
special families (trucks, legends, bonus). In a championship the field is cup
cars plus one truck, plus the legend of the locale in a Legend championship.

**How well they drive** **[E]**:

- engine power is a byte in which 204 is what the player has. The computer's
  drivers start from their level (`+4`): 180, 188, 194, 202 for levels 0 to 3,
  plus 0 to 7 from the rating (`rating ÷ 8`, its lowest three bits);
- the driver with the highest rating is the rival: marked in `+7`, with 4 to
  16 more, the most at the lowest level;
- below Elite, and in every class with the power-ups at their highest level,
  the power follows the distance to the player. Ahead of the player it falls,
  to nothing at 1/16 of a lap; behind, it rises by up to 10 (up to 255 with
  the most power-ups). In Elite it stays as it is;
- a rating of 56 or more (every legend and the EA Sports Car) takes every
  shortcut it can; the others never do at level 0 and at random above it,
  more often at the higher levels and the farther back they are.
