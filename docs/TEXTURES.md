# Textures

Every picture the game puts on its 3D, its HUD and its menus: in which file it
is, in which texture page and region, where it stands in video memory, what it
shows and by which name an [asset pack](MODS.md#asset-packs) replaces it.

Found on 2027-01-01 with Ghidra 12.2 on the user's executable (the routines that
load and place the pages) and by decoding every picture of the disc. Confidence,
as in [FORMATS.md](FORMATS.md): **[V]** compared with the running game, **[E]**
read in the executable or in every file concerned, **[H]** not confirmed.

**What is not here.** No picture, no palette, no code of the game and nothing
from which a picture can be made again: only numbers, sizes, places, hashes and
descriptions in our own words ([LEGAL.md](LEGAL.md)). Words painted on signs and
billboards are described, not quoted. To see the pictures use your own disc:
`nrtool cpag IMAGE FILE FOLDER` writes the pages, `nrtool lsc` the screens and
`--dump-assets` what the game uses while it runs.

## Contents

1. [How many there are](#how-many-there-are-e)
2. [A texture page](#a-texture-page-e)
3. [Where a page goes in video memory](#where-a-page-goes-in-video-memory-v)
4. [Palettes](#palettes-v) and [moving textures](#moving-textures-e)
5. [Names for asset packs](#names-for-asset-packs-v)
6. [Vehicles](#vehicles-e)
7. [Pages that every track has](#pages-that-every-track-has-e)
8. [Tracks](#tracks-e)
9. [Menus](#menus-e)
10. [Screens](#screens-e)

## How many there are **[E]**

| Where | What | Pictures |
|---|---|---|
| `GLBLDATA.PSX` | paint of the vehicles in a race: 57 models × 3 classes | 171 pages, 2431 regions |
| the 21 `.TRK` of the tracks | road, scenery, backdrop, HUD and effects: 13 pages each | 273 pages, 2743 regions |
| `CW/FEND/FE.TRK` | paint of the vehicles in the menus, and two pages for the models of the menus | 173 pages, 2497 regions |
| `CW/FEND/FE.TRK` | backgrounds, pieces and small pictures of the menus | 12 `Bmdc`, 13 `Gmdc`, 9 `Lmdc`, 27 `Tmdc` |
| `CW/FEND/FE.TRK` | side views of the vehicles and controllers | 2 `Crle`: 171 and 5 pictures |
| `CW/FEND/FE.TRK`, `GLBLDATA.PSX` | fonts | 5 and 6 `Cfnt` |
| `CW/FEND/FE.TRK` | icon of the save | 1 `McIc`, 3 pictures |
| `*.LSC` | loading, help and title screens | 70 |

The films (`.WVE`) are no textures: [FORMATS.md](FORMATS.md#wve--ea-video-v).

## A texture page **[E]**

A page is a resource `Cpag`: 256×256 texels, cut into regions. Each region is one
texture with a palette of its own. The layout of the resource is in
[FORMATS.md](FORMATS.md#cpag--texture-page-v); two things about it were found in
this survey:

- **The corners of a region are stored as v0, u0, v1, u1** (row first), both
  ends included. The routine at `80066C4C` tells it: it gets a slot, u and v, and
  compares v with bytes 0 and 2 and u with bytes 1 and 3.
- **A page of 256 colours has one palette**, whatever number its regions give.

| Routine | What it does |
|---|---|
| `80024710` | takes the resources of a file one by one and calls the loader of each type |
| `8006710C` | `Cpag`: works out the slot from the id |
| `80066D00` | reads the chunks, keeps the regions (`800B6448`, a pointer per slot) and sends the levels to video memory |
| `800669D4` | place of a level: page and corner for a slot and a level |
| `800668CC`, `8006674C` | send the palettes, give each region the number of its own |
| `80066FE0` | starts all of it again, before a file is loaded |
| `80066C4C` | finds the region at (u, v) of a slot |
| `80067218`, `800673F8`, `800674FC` | put page and palette into the texture records of the road, of the backdrop and of the models |
| `80061E94` | moves the textures that flow |

## Where a page goes in video memory **[V]**

The game numbers the pages by **slot**. Checked on a race on `MC1`: all 13 pages
of the track and the pages of the six vehicles stand, texel for texel, where this
table says.

| Slot | Page | Whole (256×256) at x, y | Half (128×128) | Quarter (64×64) | Eighth (32×32) |
|---|---|---|---|---|---|
| 0 to 7 | `Cpag` 1 to 8 | 320 + 64 × slot, 0 | page 640 + 64 × (slot ÷ 4), 256: column slot mod 2, row (slot ÷ 2) mod 2 | page 768, 256: column slot mod 4, row slot ÷ 4 | page 832, 256: u 64 + 32 × (slot mod 2), v 32 × (slot ÷ 2) |
| 8 | `Cpag` 9 | 832, 0 | | | |
| 9 | `Cpag` 10 (256 colours) | 896, 0 | page 768, 256: u 0, v 128 | page 832, 256: u 64, v 192 | page 832, 256: u 32, v 0 (16 colours) |
| 10 | `Cpag` 11 (256 colours) | 896, 256 | | | |
| 11 | `Cpag` 12 | 320, 256 | | | |
| 12 | `Cpag` 13 | 384, 256 | | | |
| 14 | vehicle of player 1 | 512, 256 | | | |
| 15 to 18 | four other vehicles | | page 576, 256, a quarter each | | |
| 19 | the last one | | page 832, 256: u 0, v 128 | | |

Places are in pixels of video memory; the address of each slot's page is the
table of 22 `u16` at `800B6418`. Only the vehicle in slot 14 has its paint in full
size: the others are drawn with the half-size level. The game takes a smaller
level the farther a face is away. In the menus three vehicles can be loaded, in
256 colours: 896, 0; 896, 256 and 768, 256.

## Palettes **[V]**

Palettes of 16 colours are given out in the order they are loaded: number n goes
to

| n | x, y |
|---|---|
| 0 to 63 | 256 + 16 × (n mod 4), 240 + n ÷ 4 |
| 64 to 255 | 16 × ((n − 64) mod 16), 244 + (n − 64) ÷ 16 |
| 256 to 575 | 16 × ((n − 256) ÷ 16), 496 + (n − 256) mod 16 |
| 576 to 1087 | 448 + 16 × ((n − 576) mod 4), 511 − (n − 576) ÷ 4 |

Palettes of 256 colours stand at 0, 240 and the lines below it. In the race that
was checked every palette of the track was found, from n = 106 on.

## Moving textures **[E]**

`TTXA` of a track's `Ctrk` (on five tracks) lists textures that flow: 28 bytes
each.

| Offset | Type | Content |
|---|---|---|
| `+0` | `u8` | not read by the two routines found |
| `+1` | `u8` | bit 0: there and back, else round and round; bit 1: moves v, else u; bit 2 is set on most, its use was not found |
| `+2` | `u8` | texels of a step |
| `+3` | `u8` | step it is at |
| `+4` | `u8` | last step |
| `+5` | `s8` | direction and steps at a time (1 or −1 on the disc) |
| `+6` | `u16` | the texture record, in bytes (number × 12) |
| `+8` | `u16` | ticks of 1/300 s between two steps: 5, 6, 10 or 20 |
| `+10` | `u16` | ticks gone by |
| `+12` | 4 × 4 `u8` | the u or v of the four corners at each level, filled in by the game |

All of them are water: the fall of `GR1` and `GR3`, the river of `BL3`, the fall
of `JT2` and the water of the port in `MC3`.

## Names for asset packs **[V]**

An asset pack names a texture by a hash of what the game sent to video memory. A
page is sent whole, so **one picture of 256×256 replaces all regions of a page**:
`textures/<pack name>.png`. The names of this document are those of the whole
page (level 0) and were compared with a dump of a race on `MC1`: every page the
game drew with had the name given here. Two pages with the same name hold the
same texels; their palettes may differ, which only the longer name
`<index>_<clut>.png` tells. The smaller levels have names of their own
(`--dump-assets` writes them).

## Vehicles **[E]**

`Cpag` `10000 + 100 × (model + 1) + 10 × class` ([VEHICLES.md](VEHICLES.md)), in
`GLBLDATA.PSX` with 16 colours for a region and a half-size level, in `FE.TRK`
with 256 colours for the page and no smaller level. Both have the same regions.
The sides of a vehicle are painted twice, left and right, one above the other.
There are 16 layouts; what each region covers was worked out from the finest
model of `GLBLDATA.PSX`, by the faces that use it: how they look and where they
are. "Not used" means that no face of that model uses it.

### Cup cars and the EA Sports Car (models 0 to 32 and 56)

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 88, 72 | 104×40 | boot lid |
| 1 | 0, 160 | 88×48 | front wing, one side: wheel opening and small sponsors |
| 2 | 88, 160 | 168×48 | door and rear wing, one side: number, main sponsor, wheel opening |
| 3 | 88, 0 | 168×72 | rear: rear bumper and the upright part over it |
| 4 | 192, 72 | 64×64 | roof with the number |
| 5 | 136, 144 | 16×16 | roof pillar |
| 6 | 0, 208 | 88×48 | front wing, other side |
| 7 | 88, 208 | 168×48 | door and rear wing, other side |
| 8 | 0, 112 | 136×48 | front bumper with lamps and grille |
| 9 | 0, 0 | 88×112 | bonnet; in Pro and Elite with the engine through it |
| 10 | 136, 128 | 48×8 | strip beside the windscreen |
| 11 | 136, 120 | 48×8 | edge of the spoiler |
| 12 | 152, 136 | 104×24 | rear side window and pillar |
| 13 | 136, 112 | 56×8 | not used |
| 14 | 184, 120 | 8×16 | not used |
| 15 | 136, 136 | 16×8 | not used |

### Trucks (models 33 to 39)

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 184, 144 | 16×16 | not used |
| 1 | 136, 72 | 48×8 | not used |
| 2 | 88, 0 | 168×64 | rear: tailgate and bumper |
| 3 | 200, 152 | 56×8 | small level parts inside the loading bed |
| 4 | 0, 160 | 256×96 | both sides, one above the other: numbers, sponsors, wheel openings |
| 5 | 0, 112 | 136×48 | front bumper with lamps and grille |
| 6 | 136, 64 | 48×8 | inner sides of the cabin and bed |
| 7 | 88, 64 | 48×48 | pillar of the cabin with small sponsors |
| 8 | 200, 144 | 56×8 | back wall of the cabin |
| 9 | 136, 80 | 48×80 | roof with the number |
| 10 | 184, 64 | 72×80 | bonnet; in Pro and Elite with the engine through it |
| 11 | 0, 0 | 88×112 | cover of the loading bed |

### Legends (models 40 to 46)

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 248, 112 | 8×24 | not used |
| 1 | 192, 112 | 32×16 | not used |
| 2 | 152, 112 | 24×16 | not used |
| 3 | 176, 96 | 16×32 | not used |
| 4 | 88, 0 | 16×40 | not used |
| 5 | 152, 136 | 104×24 | rear side window and pillar |
| 6 | 88, 96 | 88×16 | edge of the rear spoiler |
| 7 | 224, 112 | 24×24 | end plate of the spoiler |
| 8 | 152, 128 | 72×8 | strip beside the windscreen |
| 9 | 88, 40 | 104×56 | boot lid |
| 10 | 104, 0 | 152×40 | rear bumper |
| 11 | 0, 112 | 152×48 | front bumper |
| 12 | 0, 160 | 256×96 | both sides, one above the other: numbers, names, wheel openings |
| 13 | 192, 40 | 64×72 | roof with the number |
| 14 | 0, 0 | 88×112 | bonnet; in Pro and Elite with the engine through it |

### Sprint (model 47)

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 16, 0 | 88×72 | engine: carburettor, exhaust pipes, block |
| 1 | 0, 200 | 256×56 | sides of the body, tank and a pair of pipes |
| 2 | 104, 0 | 152×64 | cockpit: dashboard, seat, fuel cell |
| 3 | 0, 0 | 16×200 | axles and bars |
| 4 | 160, 144 | 96×56 | large wing, upright plates |
| 5 | 96, 72 | 64×48 | side plates of the small wing |
| 6 | 16, 72 | 80×128 | bonnet and tail, from above |
| 7 | 96, 120 | 64×80 | nose, from above |
| 8 | 160, 64 | 96×80 | wings and front, seen from the front |
| 9 | 104, 64 | 56×8 | not used |

### Loader (model 48), Rookie and Pro; in Elite regions 2 and 3 have changed places

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 136, 0 | 32×56 | not used |
| 1 | 40, 0 | 96×56 | rear with lamps |
| 2 | 168, 0 | 88×128 | roof and engine cover |
| 3 | 0, 0 | 40×56 | side of the shovel |
| 4 | 0, 128 | 256×128 | cabin with its windows, arms, chassis |
| 5 | 0, 56 | 168×72 | shovel, inside and outside |

### Jet Car (model 49), Rookie

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 0, 64 | 64×24 | not used |
| 1 | 0, 16 | 120×48 | not used |
| 2 | 0, 0 | 256×16 | not used |
| 3 | 0, 208 | 256×48 | one side |
| 4 | 0, 88 | 256×80 | body from above |
| 5 | 120, 16 | 88×72 | rear with the nozzles |
| 6 | 0, 168 | 256×40 | other side |
| 7 | 208, 16 | 48×72 | tail fins |
| 8 | 64, 64 | 56×24 | windscreen |

### Jet Car, Pro: the same parts in another order

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 0, 208 | 256×48 | one side |
| 1 | 0, 88 | 256×80 | body from above |
| 2 | 120, 16 | 88×72 | rear with the nozzles |
| 3 | 0, 168 | 256×40 | other side |
| 4 | 208, 16 | 48×72 | tail fins |
| 5 | 64, 56 | 56×32 | windscreen |
| 6 | 0, 56 | 64×32 | not used |
| 7 | 0, 16 | 120×40 | not used |
| 8 | 0, 0 | 256×16 | not used |

### Jet Car, Elite

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 0, 208 | 256×48 | one side |
| 1 | 0, 0 | 120×88 | engine and its supports |
| 2 | 0, 88 | 256×80 | body from above |
| 3 | 120, 16 | 88×72 | rear with the nozzles |
| 4 | 0, 168 | 256×40 | other side |
| 5 | 208, 0 | 48×88 | tail fins |
| 6 | 120, 0 | 88×16 | not used |

### Tow Truck (model 50)

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 0, 0 | 88×192 | bonnet, roof and loading area from above |
| 1 | 88, 0 | 80×32 | back wall of the cabin |
| 2 | 88, 104 | 120×88 | front: bumper, lamps, radiator, windscreen |
| 3 | 88, 32 | 80×24 | lower side of the crane |
| 4 | 168, 0 | 32×64 | side plate with the name of the firm |
| 5 | 208, 136 | 48×56 | lamps and side plates |
| 6 | 200, 0 | 56×56 | not used |
| 7 | 88, 56 | 80×48 | rear with lamps and steps |
| 8 | 168, 64 | 88×32 | sides of the crane |
| 9 | 0, 192 | 256×64 | sides: doors, wheel openings, name of the firm |
| 10 | 208, 96 | 48×40 | sides of the lamp bar |
| 11 | 168, 96 | 40×8 | not used |
| 12 | 200, 56 | 56×8 | not used |

### Chicken Truck (model 51), Rookie and Pro

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 0, 112 | 48×40 | front wing with the wheel opening |
| 1 | 48, 112 | 40×40 | step and tank |
| 2 | 88, 0 | 168×112 | loading area from above |
| 3 | 0, 0 | 88×112 | bonnet and windscreen |
| 4 | 0, 184 | 80×72 | tailgate with a sign |
| 5 | 40, 152 | 40×32 | hatch in the roof |
| 6 | 0, 152 | 40×32 | head lamps |
| 7 | 168, 112 | 88×40 | front bumper |
| 8 | 80, 152 | 176×104 | sides of the load: crates, hens, the cook |
| 9 | 88, 112 | 40×40 | roof of the cabin |
| 10 | 128, 112 | 40×40 | door with the cook |

### Chicken Truck, Elite

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 0, 112 | 48×40 | front wing with the wheel opening |
| 1 | 0, 0 | 88×112 | bonnet, windscreen and front |
| 2 | 48, 112 | 40×40 | not used |
| 3 | 88, 0 | 168×112 | loading area and rear |
| 4 | 0, 184 | 80×72 | roof of the load |
| 5 | 40, 152 | 40×32 | hatch in the roof |
| 6 | 0, 152 | 40×32 | not used |
| 7 | 168, 112 | 88×40 | lower edges |
| 8 | 80, 152 | 176×104 | sides of the load: crates, hens, the cook |
| 9 | 88, 112 | 40×40 | roof of the cabin |
| 10 | 128, 112 | 40×40 | door with the cook |

### RV (model 52)

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 88, 80 | 72×64 | rear with a spare wheel cover and stickers |
| 1 | 160, 0 | 96×48 | not used |
| 2 | 72, 200 | 184×56 | one side |
| 3 | 88, 32 | 72×40 | not used |
| 4 | 24, 0 | 64×40 | spare wheel and bumper parts |
| 5 | 72, 144 | 184×56 | other side |
| 6 | 0, 136 | 72×120 | roof |
| 7 | 24, 40 | 64×96 | tank and step |
| 8 | 88, 0 | 72×32 | not used |
| 9 | 160, 56 | 96×88 | front: windscreen, grille, lamps |
| 10 | 0, 0 | 24×136 | not used |
| 11 | 88, 72 | 72×8 | not used |
| 12 | 72, 136 | 16×8 | not used |
| 13 | 160, 48 | 96×8 | not used |

### Golf Cart (model 53)

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 144, 0 | 112×128 | rear with the logo of the racing series, and the seat |
| 1 | 144, 128 | 112×24 | seat |
| 2 | 0, 0 | 96×152 | roof and the back of the driver's seat |
| 3 | 96, 0 | 48×152 | golf bags with clubs |
| 4 | 104, 152 | 152×104 | sides with window nets |
| 5 | 0, 152 | 104×104 | front with the windscreen |

### Hot Rod (model 54)

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 0, 0 | 256×256 | the whole car: one region for all of it |

### Road Captain (model 55)

| Region | u, v | Size | Part |
|---|---|---|---|
| 0 | 160, 64 | 96×56 | not used |
| 1 | 96, 176 | 160×80 | sides: door, windows, rear wing |
| 2 | 0, 200 | 96×56 | sides: front wing |
| 3 | 0, 176 | 96×24 | sills and small parts |
| 4 | 0, 120 | 256×56 | body from above: bonnet, roof, boot |
| 5 | 0, 64 | 160×56 | front with lamps and grille |
| 6 | 0, 0 | 160×64 | rear with lamps and exhausts |
| 7 | 160, 0 | 96×64 | windscreen frame |

### Pack names of the vehicles

"Whole" is the page of player 1 in a race, "half" the one of everybody else.

| Model | Rookie: whole, half | Pro: whole, half | Elite: whole, half |
|---|---|---|---|
| 0 | `f3df47a89d63f21e` `d7ef1cf470545081` | `708a3d12af8cf411` `65fd350e067f174b` | `f347c72be43dac4d` `10978f1750101ea0` |
| 1 | `3920eeca78e8a156` `01bbaa3098b9c30c` | `218395284edf2e80` `a57e58faea00fb55` | `d68457ce15dcef20` `d548e11a1423d885` |
| 2 | `4b73c76f3f127a7b` `d78d4f59e248ccd6` | `c5b1711b92fbd1dc` `79a9614756445657` | `2118e0a89ff02a63` `17d9a7b5d3e471ce` |
| 3 | `81440ba6bf9e25e6` `1413bf624de227ef` | `1e2bfcc8b85377cc` `a3b3b357d302bdda` | `98a5b317b42607e8` `1e3a0a46b49f5e19` |
| 4 | `e535b46486b9fe9b` `b737eed085258435` | `203a3662a7caa33c` `e494058e5512092e` | `dc93300c73e1d933` `ada4b10ffabf0579` |
| 5 | `df37f2a952edf02d` `3f12d24f303719a9` | `82b489921c134f64` `bcc5d55aa4da6452` | `77d55000e2083035` `c2f9c294f09df775` |
| 6 | `a4a8e0525dd319bc` `1299e2fecd6513eb` | `df28c96c1eab431c` `493c992a217f6265` | `aa4623b966e36247` `814f0aadcf40bf0e` |
| 7 | `050eb05749fadc6c` `c3c5600203613a2d` | `89343feaa5012a3e` `e8d1c35d36f7405f` | `ea1a81a968c40149` `b30ead7465f2f696` |
| 8 | `40c97f792b09365c` `5d6ec9df37b16436` | `994bce8633ee9198` `091ff9c979a59228` | `2f503836e0e7ea79` `5ac39dace57dec7e` |
| 9 | `efd5d5408c2bfea6` `0fe88ac6ced6e246` | `b316b6bf080a55ae` `568774c72a5a6cbe` | `d3e7a94b1cf9628b` `9903c6283ffa20cf` |
| 10 | `09d4ad2922fd043c` `84f679dd00470afe` | `f3d2b9eb095e8a39` `c193b63da1fb69d7` | `401e4e5ef53bee88` `33425e591296fd1e` |
| 11 | `874d73d72a934d52` `63a7523c71b668e7` | `17fdfa6f571f53f6` `c5779432ebe207dc` | `5d47fe95b9601260` `52eff921030a7f2c` |
| 12 | `1e99bbb11de36b42` `91206a66a8a3f001` | `1bd0c4782a2ae2ae` `ee04630dd15f434b` | `406dd7acf84be1b7` `760a0bcecb342f78` |
| 13 | `642bd3fe7e9967a2` `ae6498f16092c1eb` | `4c5a2787f666bc2f` `3cdaeed34385736e` | `79b3c6641db20f0d` `c1faeac4407f791b` |
| 14 | `ddacce20989b21b2` `4e449f0a21289685` | `105217d39020a535` `5b537dcba5fa8b24` | `a1e8f5bcd0f4b4c0` `6af8e421c16883c1` |
| 15 | `73b7f988b14013f0` `a252dc4e4b66a607` | `3cc9fa4ecb2ce2fe` `6d14f6f369ab0351` | `559d4f430d328795` `b915e6c75785db00` |
| 16 | `656f4005b71fff00` `947185f627afc1d8` | `be25702ae24eeb4f` `115521767d21c6b0` | `fa4544e81906ec92` `b3428a232dce9e25` |
| 17 | `eac1d3529b5cf660` `1b575eeca60e53ff` | `efaa28eeebd36b99` `5c76c6396e685990` | `1775a3b5a79274a6` `97183ec57fadfde0` |
| 18 | `6270b5b5c778b603` `50859b04b33000dd` | `035fa95f155f756d` `2a5e04a21835e3b2` | `d316b79940ec2fbd` `20f3f2257575d5e3` |
| 19 | `ec58857a0c728b37` `53e65f4fedfc0ee1` | `ffda78f5fab35e58` `7b63077f689d5aa5` | `b4451ac3ada7a5de` `877dbd016fa08191` |
| 20 | `cd0d7c94661b0000` `7dce42f057def245` | `b8672b5a12c08332` `0915a2ba4c5f089a` | `74d8cc3bb2f1a9c1` `d140384e9388e671` |
| 21 | `97089299ca2f6927` `5ad86dbb390dfd9d` | `c830bd353e577731` `bcb4b7c6bb4946e0` | `114ab4c7eb6b9489` `b22d924e65523538` |
| 22 | `5627fb4fec0ce9c5` `3f6e00515835c700` | `1e323f6c9e99c5ad` `3e252be9a4576899` | `b1146a97d915fd34` `5454d13a26ba5b05` |
| 23 | `51a9d787831ac7c5` `155f4535533ca0c0` | `b3c30740d30699ee` `0c0b50678c43330e` | `ff697c190b756a0c` `51f1b3ea7ffc127f` |
| 24 | `d1e8b7b84a509ff9` `c37d053617b6149e` | `fa80e619925723da` `465716e3601ed10e` | `426dd89e9e5e259a` `1e3600057672c580` |
| 25 | `b9994048c7b12d13` `23a64c4ba50a35f2` | `9de16843547b7e5e` `90a37ace7e745533` | `1dc51237bbd9b715` `b0d7ecc88f244f5b` |
| 26 | `5dec40483fb56099` `ca629e45e182ad3f` | `81e8e80a939ff5e7` `5014cbef665ec7b8` | `f0465c5caaf9d79d` `ebe26eab60a852c9` |
| 27 | `97e0419f5b16b162` `27a669ebd1775c5d` | `f389c5204cde06ce` `84078d54a534f872` | `2909f645d3734ff4` `5ce5fd749ac6b29b` |
| 28 | `f527ceae5f8ac6e9` `1887bef9ae841696` | `704b44cec06cf803` `3ca26dab0927b3f0` | `cd8aca1ddbac8a35` `faad8a38cd872f87` |
| 29 | `a2c3de8378c641c1` `e335edbeae83b1cc` | `501c1d946c231fda` `e445e6b6fb42e277` | `c7951665df811e13` `32ff951b7de398fd` |
| 30 | `ec753cd65ee20e16` `6a8ea23122aae8fe` | `909c9af0927f682d` `108e1d1a528f7d33` | `ad9722e0d564f9b2` `400aef88e7eaf731` |
| 31 | `0fdb92826e418c22` `f18386556aa8a01b` | `c562f7eaa5473ff7` `d7b55d5ace6188c1` | `3322a9024ef52776` `ce50fb8525020efc` |
| 32 | `f94a8d52785e665c` `aab1ec0378b12b2d` | `384e7627e56364d0` `c922c96fd21de831` | `cf5bcd0515a9e7c9` `bfee31a1f079a891` |
| 33 | `fec799a235041a71` `05c961161e0edfd1` | `26d0f5add136d239` `a9afa232989f352d` | `c8c58f0baa12ff7d` `c9c7f2d8a554847c` |
| 34 | `493f594ca17a3a26` `6099444c42f400c1` | `8c38d6a48002fbae` `4107d4c8cf63fb49` | `d278f85cc59227a1` `877f751ab06f1ed2` |
| 35 | `8db74001778c4bc7` `7dbd0492b04ec231` | `8db74001778c4bc7` `7dbd0492b04ec231` | `8db74001778c4bc7` `7dbd0492b04ec231` |
| 36 | `5a11aac96faa6574` `f146544307c86f3b` | `1685e17186a46407` `e839c7f31620ebc4` | `3751b16eb3708a52` `7aee08a0015e0994` |
| 37 | `9c963512c5f9b8b8` `fdd75575ff8f75a5` | `81e1b34b5e1df199` `de246828b205fc4a` | `9ba899688923a80d` `501b0fc2b05da1fc` |
| 38 | `c5c690a9d11b22c0` `d8b72e44f36ede64` | `5c201ba432a37fb1` `81de6828bc4d723a` | `1caaf4a64a7fa9ca` `bbe78ca2dcc5c76e` |
| 39 | `9d7b5563e9b4342d` `c0cc82ca9beca21e` | `77f82687810c4e83` `2310d4ed408b8f46` | `f3eb82129a62c3db` `74e547bc68e06b78` |
| 40 | `795250f2ffa28976` `e505071a5c633e8b` | `763f9779f1f63e9b` `360313c4bd96fc04` | `fec3dc003d5a5f1c` `9c05c0158b6d8639` |
| 41 | `6964632890b8b705` `7eaf956b5b3fb57d` | `fb2de1a2b24979ff` `277df98a98aa4e19` | `c94b2c39174985f3` `a29e2d999af5f5e5` |
| 42 | `ce7e26f6a5c86744` `9fd591b8436396a8` | `18f5d0b9327f2fa0` `60e6a41f866f456b` | `a2d393e8d81fce61` `7251f04585fa3b0c` |
| 43 | `dd1ce9bd108aeb52` `5b7e53c0928dcdd0` | `5cb6981834abd75f` `4245c36c9e6419ee` | `35ad09638a22196d` `2ab1354286de992f` |
| 44 | `a2a612120bb71ccc` `30c67fd97391874b` | `4ccf19eb5a64498c` `6f211adcf774726d` | `3c6de133603216f3` `8b10fa5fa24dfd9c` |
| 45 | `222fdbbac32471c9` `00113f20e787747c` | `64ee6f40cb70b93c` `8096ce79e5f86106` | `6eee9d8b24b1ba02` `c69fc8022c0adfbd` |
| 46 | `07e6ce24261d9f0b` `dfbf3deb68db8d5f` | `97e3fc76697ab007` `20051afac0ba1d17` | `4c4d930e5b6812b5` `cfa2d62da347a948` |
| 47 | `83b9c7b009ff5dc6` `5ac33cd6b7b7a634` | `275573aa41adaa5c` `871c2fef551633f9` | `5b6bd6ba0dedf3be` `c8265b2740ef429b` |
| 48 | `ebe845b31b6ce93c` `2d1001d9c9fc0ae1` | `9b6163924c8514fe` `3c6a434706b760fc` | `95a4246587452b85` `5635afd8c80a5643` |
| 49 | `3a11494337211804` `f5ef5498a3bd076d` | `a5b55f1e53ee72a9` `d3ef38bdca768375` | `f19c1b8116145377` `b86f2c1cdd1bc736` |
| 50 | `55010c3482c8e294` `6a45b903369875ca` | `751013eb8b79d1f2` `35fabba6c9161c6f` | `90f03b8a3d0d3129` `4b1d4535c37f21a4` |
| 51 | `c3584fea703e2172` `976a6e306631d0ee` | `d29fbb239fd027b4` `eb060dd8e0850b96` | `f02726cdf502cc43` `54f41ee6ac47b10f` |
| 52 | `c947182934949cd2` `326a80fe57eca27e` | `0569b0fa3bc316f4` `ac2989daf7388deb` | `af6fe9c9935d8189` `88f1646a9bbe9a63` |
| 53 | `f9c6fde3d63cfc30` `e6b85f37407fe6c3` | `287ae510b28446b1` `cceea5fa37faf1e5` | `0467f415ed7193aa` `3c7c20e5b5f3d465` |
| 54 | `a744623b29f4d90b` `5c62b22e16013fa4` | `f683adf7052b5b00` `9b91040a7e4d929b` | `bb65145947d998ec` `9419141407493ca9` |
| 55 | `07072d6cf9bd75fb` `96213ae8745a76c7` | `d18e2c3c8c231b3d` `041bc2ebbfa82685` | `d8ef19bc9c1e3523` `9ec6903e8ef4abaa` |
| 56 | `8e654569df1ea3a4` `1653fc911d1ed2fd` | `4e1b89f22349c7c1` `b429ec7f328b700a` | `220d675d1edffa22` `aa9fd97a08decbec` |

In the menus:

| Model | Rookie | Pro | Elite |
|---|---|---|---|
| 0 | `d44013a14fd77b10` | `4e0717d6c337f3b1` | `76e7b2172f96a7fa` |
| 1 | `da561716320efc5f` | `1a2a9dc7cb6031e0` | `8d57840bf92dc823` |
| 2 | `ae5fc102e08ddcf3` | `b424811184cb0a0f` | `dcdfe7027d87343b` |
| 3 | `994f7f56cd759081` | `3487ee0e7c7280f3` | `a591f91554e4f5da` |
| 4 | `bf80ffc142147c32` | `5bf5a58e39bc6512` | `d6005771388643e1` |
| 5 | `1cf5532029ef26b8` | `a1339537584666da` | `687b830778725a0e` |
| 6 | `8dd3df9e16acd1d3` | `a030308d61973105` | `66dff901699f8b33` |
| 7 | `c1351dbc78a5170a` | `a5976534a8f235dc` | `6eb912f0b85ccc46` |
| 8 | `05404fdaf1fac2e3` | `fbfbc05d7808ed4a` | `fadc69dbc2d093b6` |
| 9 | `c1f09d70316ad5a5` | `99b56fc28f0d87a8` | `86d8840a93180b4f` |
| 10 | `1a0c1d34457fbb25` | `3fe6ea47ee413c29` | `07522a60c9f4a842` |
| 11 | `0b392e851e6d956b` | `0cfe7af6ed259977` | `890d3512756a269b` |
| 12 | `3335f3a5df414307` | `2e6a38ea32adc3db` | `2ca07be2d647a34b` |
| 13 | `e78082a733ffaa4f` | `75495c7de62defb3` | `f6210dadbe9c0928` |
| 14 | `b45af5a2087092d9` | `8d3bc95f2b6bb482` | `d7f5c206ce69768c` |
| 15 | `645adb66e8f3264d` | `e0a4bccebdd3f978` | `b8c3e0174047c6ed` |
| 16 | `dc3b0bb4e10fccfc` | `0698c87fbd36253c` | `8831bfa8cc2dc629` |
| 17 | `da45b238f2b82962` | `e6e17e45f44150bd` | `fc5b81f96a6efb3e` |
| 18 | `27c53ad62e608b0c` | `0e6e2f5b67647ffd` | `8f3a46ffcd653fbc` |
| 19 | `92a3736af8924ccc` | `15f3f58c17100aeb` | `7dbfe7eb71e8b02e` |
| 20 | `bbbb874898e69ecc` | `b1a49505b90bdd71` | `21a5edb76821d41a` |
| 21 | `7e94725c80082853` | `496a2c5acf2c8b0a` | `a109e726f9aa823d` |
| 22 | `7c9d4fcdd15659a1` | `c236477d527ce0c6` | `0567cd2d96e78302` |
| 23 | `f9627fcb0f2e20ac` | `5b59cf6bc3081f93` | `8d379f1894d0e49e` |
| 24 | `067a3e60bf50a974` | `062a6bc293312a8a` | `6f0f413c4407ae56` |
| 25 | `b4d56f122712c49e` | `3fab32a908b400af` | `8440ccac6a84a7be` |
| 26 | `768450ded808507e` | `90335cd25215b03a` | `dc8ef6425ef8fc49` |
| 27 | `135287f8f423358e` | `4c6ebe44aec4d7a6` | `be57ee58a059238e` |
| 28 | `e9ab924166837815` | `bd6aa0142d664c56` | `f3d8091716cf48f8` |
| 29 | `32aaec786f8a07b8` | `ab3264143e08c080` | `867ac9220e6d2676` |
| 30 | `a0d0ba13b8fb2c25` | `feb53e54ca8f9e40` | `34985b2a9058fc25` |
| 31 | `4381425a573809d0` | `60fa89e20d5c9572` | `52c5df28859db1b3` |
| 32 | `ca80d3aa7db95406` | `c7a0db7f1978976f` | `6c910ecf7a85b8e2` |
| 33 | `9db2858233a168a7` | `7de23fdc4f2c3cbc` | `5c608ce46c764186` |
| 34 | `8c89675d5bdb2ade` | `4ccc356a20ea4197` | `db020403d539fdbe` |
| 35 | `990c23ad732bb659` | `990c23ad732bb659` | `990c23ad732bb659` |
| 36 | `a95d7c98a7fee1d7` | `8c11cf08117a9567` | `edd1f6298fe11090` |
| 37 | `2746de028c0ea6f8` | `2201804ae9fa0bbe` | `2ac5079b307cd86a` |
| 38 | `cea5aebebd76bc08` | `52b694a3270b022f` | `f62520b28e56e0c8` |
| 39 | `212d1426a578ca1f` | `acc0ee4d9eeef561` | `794339e0c99bfe53` |
| 40 | `fd789913253a7c2d` | `04216f432a7bbf18` | `48aea4ed2ee324da` |
| 41 | `e0dcd91df00e154d` | `e6494cd9a0aa1205` | `f80ce8850ad86ca5` |
| 42 | `d1c52b536f7bf174` | `ba26e003c8edf8a6` | `944fdb3d1578f442` |
| 43 | `b5a46eb08ab504c6` | `bb71f0c1cfb38c70` | `5c4a5b9103164143` |
| 44 | `bc62df8eb69a735c` | `a21075e728c9e931` | `d1a024663130c3d1` |
| 45 | `44bce63af03d3c43` | `82270585fc93b572` | `41940a3904f7f154` |
| 46 | `1979f799d980bb17` | `54b25af6d2acffef` | `f2a12b57528897be` |
| 47 | `bca155bb1a46b203` | `8ae561743eda3218` | `f0c657b3b0724c66` |
| 48 | `26161f3e9040f844` | `f698648feea92627` | `9115ee7121649828` |
| 49 | `0dab003390851518` | `2b63174f18cc90dd` | `aeeae317fbe8fb44` |
| 50 | `cdf2e86571a72a90` | `a2cae04770911518` | `e9185a5886fa91a3` |
| 51 | `0e6b9a7ab2ca655a` | `235c503cf0621c8d` | `e4ac72c45963038e` |
| 52 | `4680b1e154c51a55` | `533bec278cb0eb99` | `2b233bf08f25860d` |
| 53 | `983cb7ba3816b709` | `f212ae554a38ebae` | `39e02e5226d412c2` |
| 54 | `816ed416dd6ffa0d` | `16a9e52d781bd653` | `2ea3c2b252d57ade` |
| 55 | `0b153d28026d4453` | `6c56d2677cc453ee` | `12c3e775774a2665` |
| 56 | `f831a03709ccea2f` | `8e22f470493974f9` | `caa812c0ef7b1e1d` |

## Pages that every track has **[E]**

### Page 8: wheels, signs, effects

The same on all 21 tracks, pack name `3fba14c530d541ef`; slot 7.

| Region | u, v | Size | What it is |
|---|---|---|---|
| 0 | 64, 160 | 64×32 | black |
| 1 | 64, 0 | 32×64 | name plate of a Legend, and two dark fields |
| 2 | 64, 96 | 64×32 | logo of the game, for the gate at the start |
| 3 | 96, 128 | 32×32 | dark side of a wheel arch |
| 4 | 48, 144 | 32×16 | parts of a front bumper, lower half |
| 5 | 48, 128 | 16×16 | parts of a front bumper, upper half |
| 6 | 0, 0 | 64×64 | blurred road, for the road at speed |
| 7 | 64, 128 | 16×16 | blank |
| 8 | 96, 64 | 32×32 | logo of the maker's sports games |
| 9 | 80, 208 | 16×16 | snowflake (freeze) |
| 10 | 80, 224 | 16×32 | tuft of grass, and blades in the air |
| 11 | 96, 192 | 32×32 | flash of a collision |
| 12 | 160, 64 | 8×16 | lamps of the start signal |
| 13 | 80, 128 | 16×32 | dark blue |
| 14 | 0, 160 | 64×32 | concrete slab |
| 15 | 128, 64 | 32×64 | concrete and wood, for broken pieces |
| 16 | 192, 32 | 32×32 | orange road works sign |
| 17 | 80, 192 | 16×16 | white spark |
| 18 | 128, 0 | 64×64 | four yellow signs for bends |
| 19 | 64, 64 | 32×32 | edge of a white round, for the gate at the start |
| 20 | 64, 224 | 16×32 | flame of the exhaust |
| 21 | 96, 0 | 16×64 | dark wooden post |
| 22 | 192, 0 | 64×32 | black |
| 23 | 64, 192 | 16×16 | brown ball, for pieces of earth |
| 24 | 0, 192 | 64×64 | cloud of smoke |
| 25 | 0, 128 | 48×32 | air intake and black grille |
| 26 | 192, 64 | 64×64 | red and white road barriers with a lamp |
| 27 | 64, 208 | 16×16 | piece of brown rock |
| 28 | 224, 32 | 32×32 | yellow barrel with black stripes |
| 29 | 112, 0 | 16×64 | ladder of a fence |
| 30 | 192, 128 | 64×64 | tyre with its rim |
| 31 | 0, 64 | 64×64 | tyre with its rim, blurred (turning fast) |
| 32 | 192, 192 | 64×64 | floor of a car, rear |
| 33 | 128, 128 | 64×128 | floor of a car: frame, exhausts, wheel arches |
| 34 | 168, 64 | 24×64 | road cone, two pieces |
| 35 | 160, 80 | 8×48 | stripes of a road cone and a red post |
| 36 | 96, 224 | 32×32 | black |

### Page 9: HUD and reflections

Slot 8. Every track has its own, because its map is in it; the numbers of the
regions change with it, the places do not (`GR3` has the icons one line higher).
The other regions of the page are empty: some show words of the makers, that the
room is reserved.

| u, v | Size | What it is |
|---|---|---|
| 0, 0 | 24×24 to 68×72 | map of the track, white outline with the start marked; drawn at the lower left by `8004274C` |
| 128, 0 | 64×64 | rev counter with the boxes for gear and speed (`800430E4`) |
| 192, 0 | 4×16 to 4×64 | coloured dots for the vehicles on the map **[H]** |
| 196, 0 | 59×31 | digits 1 to 9 and the frame of the other gauge (`800430E4`) |
| 200, 31 | 55×2 | bar from green to red |
| 0, 84 to 100, 84 | 20×20 each | icons of the power-ups 0 to 5: fuel, freeze, shield, rocket, oil, storm (`80042544`) |
| 0, 104 to 80, 104 | 20×20 each | icons of the power-ups 6 to 10: tyre, twister, joker, hammer, shockwave |
| 128, 64 | 128×64 | half of a white ring with a glowing ball, for effects **[H]** |
| 0, 128 | 128×128 | reflections on the paint, first picture: a sky seen from below; lights of the city on `MC1` to `MC3` |
| 128, 128 | 128×128 | reflections, second picture: lamps and streaks; brown clouds on `BL3`. Bit 7 of `+0x4A` of a drawn model chooses it (`80015B74`) |

The icon of power-up n is at u = 20 × (n mod 6), v = 84 or 104. The numbers are
the ones of [SPEECH.md](SPEECH.md#events).

### Page 13: trial version

The same on all 21 tracks, pack name `ad9833f862db1bac`; slot 12. Two pictures in use, three
regions empty.

| Region | u, v | Size | What it is |
|---|---|---|---|
| 0 | 128, 64 | 128×192 | empty |
| 1 | 0, 32 | 64×224 | empty |
| 2 | 64, 0 | 64×256 | empty |
| 3 | 0, 0 | 64×32 | logo of the game with the mark of a trial version; `8004304C` can draw it in a corner of the picture |
| 4 | 128, 0 | 128×64 | blurred light road, for the road at speed |

## Tracks **[E]**

Pages 1 to 7 are the road and the scenery, 10 mixed, with more colours, 11 and 12
the backdrop (11 in 256 colours). `3.2` is region 2 of page 3. "Filler" is the
plain green or white of a region nobody painted, "empty" the squares in dark
colours that mark free room. Slot = page − 1. What a track's record number
means is in [FORMATS.md](FORMATS.md#ttex--texture-regions-of-the-mesh-v).

### `GR1` Copper Canyon

Pages `CW/LOCGR/GR1.TRK`: 1559 texture records, 11 of them move (in `7.0`).

| Page | Pack name | Regions |
|---|---|---|
| 1 | `6ccc4b702e03a309` | 12 |
| 2 | `2d5218bc36ffec77` | 1 |
| 3 | `987d4482985af70e` | 1 |
| 4 | `66be14ef1dbfa5c1` | 1 |
| 5 | `26758642d26bcd43` | 10 |
| 6 | `289d9d5fba1d2337` | 11 |
| 7 | `e0a7567753374940` | 6 |
| 9 | `2f33cc6d8e26ff52` | 27 |
| 10 | `20bce2e4682d7446` | 1 |
| 11 | `7641971cbf238694` | 1 |
| 12 | `29f47fa55a0021bb` | 5 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 192, 192 | 32×32 | corner of a white building front, in four parts with the opening cut out |
| `1.1` | 224, 192 | 32×32 | corner of a white building front, in four parts with the opening cut out |
| `1.2` | 0, 0 | 64×64 | red drinks can with a polar bear |
| `1.3` | 192, 224 | 32×32 | corner of a white building front, in four parts with the opening cut out |
| `1.4` | 64, 0 | 192×64 | edge from dry grass to gravel |
| `1.5` | 224, 224 | 32×32 | corner of a white building front, in four parts with the opening cut out |
| `1.6` | 64, 128 | 64×64 | green bush |
| `1.7` | 0, 64 | 64×128 | pine tree, upright |
| `1.8` | 64, 64 | 192×64 | edge from dry grass to bare earth |
| `1.9` | 128, 128 | 128×64 | bare earth |
| `1.10` | 128, 192 | 64×64 | pale rough plaster |
| `1.11` | 0, 192 | 128×64 | pine tree, lying on its side |
| `2.0` | 0, 0 | 256×256 | brown cliff face |
| `3.0` | 0, 0 | 256×256 | three pictures: dry sloping rock, a wall of blue mosaic tiles, a yellow lamp in a dark frame |
| `4.0` | 0, 0 | 256×256 | white water of a river |
| `5.0` | 128, 224 | 64×32 | white louvres |
| `5.1` | 192, 224 | 64×32 | brick front with windows |
| `5.2` | 0, 192 | 128×64 | row of green trees |
| `5.3` | 192, 192 | 64×32 | steel guard rail over grass |
| `5.4` | 128, 192 | 64×32 | low stone wall |
| `5.5` | 192, 0 | 64×32 | building corner against the dark, two halves |
| `5.6` | 0, 64 | 256×128 | forest edge with bare trunks |
| `5.7` | 128, 0 | 64×64 | tree trunk and the start of the crown |
| `5.8` | 192, 32 | 64×32 | building corner against the dark, two halves |
| `5.9` | 0, 0 | 128×64 | leafy tree, lying on its side |
| `6.0` | 0, 64 | 64×64 | grey-green planks |
| `6.1` | 128, 128 | 128×64 | hotel sign, lying on its side |
| `6.2` | 64, 64 | 64×64 | riveted pale metal panels |
| `6.3` | 128, 64 | 64×64 | wooden rail over planks |
| `6.4` | 192, 64 | 64×64 | orange road works sign |
| `6.5` | 192, 0 | 64×64 | yellow narrow bridge sign |
| `6.6` | 128, 0 | 64×64 | no entry sign |
| `6.7` | 0, 0 | 64×64 | blue corrugated metal |
| `6.8` | 64, 0 | 64×64 | weathered planks |
| `6.9` | 128, 192 | 128×64 | dirty concrete with pipes |
| `6.10` | 0, 128 | 128×128 | white plaster, a wall with a window, dirty concrete with a grille |
| `7.0` | 0, 0 | 64×128 | falling water |
| `7.1` | 0, 128 | 64×128 | dirty snow |
| `7.2` | 64, 128 | 192×128 | yellow and grey stripes, and the red front of a casino |
| `7.3` | 128, 64 | 128×64 | blue sign of a power company |
| `7.4` | 128, 0 | 128×64 | white billboard with a dancer |
| `7.5` | 64, 0 | 64×128 | billboard of a hot dog seller |
| `10.0` | 0, 0 | 256×256 | blue mosaic of the tunnel; road with its lines, sand, chequered line |
| `11.0` | 0, 0 | 256×256 | mountains with snow, two strips |
| `12.0` | 0, 64 | 128×64 | dark hills over a lake |
| `12.1` | 128, 0 | 128×64 | city skyline by day |
| `12.2` | 0, 0 | 128×64 | pale hills with pines |
| `12.3` | 128, 64 | 128×192 | sand hill with bushes, and an empty rest |
| `12.4` | 0, 128 | 128×128 | red rocks with bushes |

### `GR2` Golden Rule

Pages `CW/LOCGR/GR2.TRK`: 1639 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `599ea99f5b900e88` | 8 |
| 2 | `2d5218bc36ffec77` | 1 |
| 3 | `2d5218bc36ffec77` | 1 |
| 4 | `4342392acefd5615` | 7 |
| 5 | `6a38ff739b27b9a1` | 10 |
| 6 | `21f152c0481750ce` | 9 |
| 7 | `c06a2e49268aab13` | 4 |
| 9 | `151cc6a9c3798f4a` | 27 |
| 10 | `90e298dc89f604d1` | 1 |
| 11 | `6de3e59cf7b4615d` | 1 |
| 12 | `44bd364570a3d033` | 5 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 192, 192 | 64×64 | white plaster panel |
| `1.1` | 0, 0 | 64×64 | red drinks can with a polar bear |
| `1.2` | 64, 128 | 64×64 | green bush |
| `1.3` | 0, 64 | 64×128 | pine tree, upright |
| `1.4` | 64, 0 | 192×128 | dry grass beside gravel and bare earth |
| `1.5` | 128, 128 | 128×64 | bare earth |
| `1.6` | 128, 192 | 64×64 | concrete |
| `1.7` | 0, 192 | 128×64 | pine tree, lying on its side |
| `2.0` | 0, 0 | 256×256 | brown cliff face |
| `3.0` | 0, 0 | 256×256 | the same cliff face again |
| `4.0` | 0, 0 | 128×128 | railway track seen from above |
| `4.1` | 0, 128 | 128×128 | walls of a mine with a lamp |
| `4.2` | 128, 0 | 64×64 | yellow and grey stripes |
| `4.3` | 192, 0 | 64×64 | atom symbol |
| `4.4` | 128, 64 | 128×64 | billboard with a man on a llama |
| `4.5` | 128, 128 | 128×64 | painted graffiti |
| `4.6` | 128, 192 | 128×64 | brick garage with two doors |
| `5.0` | 128, 224 | 64×32 | white louvres |
| `5.1` | 192, 224 | 64×32 | brick front with windows |
| `5.2` | 0, 192 | 128×64 | row of green trees |
| `5.3` | 192, 192 | 64×32 | steel guard rail over grass |
| `5.4` | 128, 192 | 64×32 | low stone wall |
| `5.5` | 192, 0 | 64×32 | pale rough plaster, two halves |
| `5.6` | 0, 64 | 256×128 | forest edge with bare trunks |
| `5.7` | 128, 0 | 64×64 | old dark boards |
| `5.8` | 192, 32 | 64×32 | pale rough plaster, two halves |
| `5.9` | 0, 0 | 128×64 | leafy tree, lying on its side |
| `6.0` | 128, 64 | 32×64 | grey tower block |
| `6.1` | 128, 128 | 128×64 | hotel sign, lying on its side |
| `6.2` | 0, 0 | 128×128 | warning notice of an abandoned mine, with a skull |
| `6.3` | 160, 64 | 32×64 | red tower block |
| `6.4` | 192, 64 | 64×64 | orange road works sign |
| `6.5` | 192, 0 | 64×64 | grey dip in the road sign |
| `6.6` | 128, 0 | 64×64 | no entry sign |
| `6.7` | 128, 192 | 128×64 | dirty concrete with pipes |
| `6.8` | 0, 128 | 128×128 | concrete: with a rail, with a round lamp, with a grille |
| `7.0` | 0, 128 | 256×128 | red front of a casino, the whole of it |
| `7.1` | 0, 64 | 256×64 | pale house wall with two dark windows, and the front of a bus |
| `7.2` | 128, 0 | 128×64 | plain wall over a row of windows |
| `7.3` | 0, 0 | 128×64 | front in the Spanish style with a name board |
| `10.0` | 0, 0 | 256×256 | road with its lines, gravel, chequered line; billboard of an aquarium |
| `11.0` | 0, 0 | 256×256 | mountain with snow over a forest; yellow slope |
| `12.0` | 0, 64 | 128×64 | four tower blocks |
| `12.1` | 0, 0 | 256×64 | four more tower blocks and a city skyline by day |
| `12.2` | 128, 64 | 128×64 | pale hills with pines |
| `12.3` | 128, 128 | 128×128 | blank |
| `12.4` | 0, 128 | 128×128 | four more tower blocks, and an empty rest |

### `GR3` Silver Falls

Pages `CW/LOCGR/GR3.TRK`: 2040 texture records, 6 of them move (in `7.0`).

| Page | Pack name | Regions |
|---|---|---|
| 1 | `b1a23a66e780bb6f` | 11 |
| 2 | `2d5218bc36ffec77` | 1 |
| 3 | `8cccd267ad713cbc` | 1 |
| 4 | `a238ee955fc27dba` | 1 |
| 5 | `c8e904c7d81688df` | 10 |
| 6 | `1a89563160339643` | 12 |
| 7 | `172d921a30d216d3` | 6 |
| 9 | `52ecc48b51ebc203` | 33 |
| 10 | `ac9a1ceca3317d88` | 1 |
| 11 | `7641971cbf238694` | 1 |
| 12 | `f5c6568889ad8952` | 5 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 192, 192 | 32×32 | wheel of a parked lorry |
| `1.1` | 224, 192 | 32×32 | its door |
| `1.2` | 0, 0 | 64×64 | red drinks can with a polar bear |
| `1.3` | 192, 224 | 32×32 | its windscreen |
| `1.4` | 64, 0 | 192×128 | dry grass beside gravel and bare earth |
| `1.5` | 128, 128 | 128×64 | bare earth |
| `1.6` | 224, 224 | 32×32 | its grille |
| `1.7` | 64, 128 | 64×64 | green bush |
| `1.8` | 0, 64 | 64×128 | pine tree, upright |
| `1.9` | 128, 192 | 64×64 | concrete |
| `1.10` | 0, 192 | 128×64 | pine tree, lying on its side |
| `2.0` | 0, 0 | 256×256 | brown cliff face |
| `3.0` | 0, 0 | 256×256 | sloping rock with cracks |
| `4.0` | 0, 0 | 256×256 | three pictures: dark blue water, the wall of a cave, the walls of a mine with a lamp |
| `5.0` | 128, 224 | 64×32 | white louvres |
| `5.1` | 192, 224 | 64×32 | brick front with windows |
| `5.2` | 0, 192 | 128×64 | row of green trees |
| `5.3` | 192, 192 | 64×32 | steel guard rail over grass |
| `5.4` | 128, 192 | 64×32 | low stone wall |
| `5.5` | 192, 0 | 64×32 | red container |
| `5.6` | 0, 64 | 256×128 | forest edge with bare trunks |
| `5.7` | 128, 0 | 64×64 | tree trunk and the start of the crown |
| `5.8` | 192, 32 | 64×32 | window with a grating |
| `5.9` | 0, 0 | 128×64 | leafy tree, lying on its side |
| `6.0` | 0, 64 | 64×64 | roof tiles |
| `6.1` | 128, 128 | 128×64 | hotel sign, lying on its side |
| `6.2` | 64, 64 | 64×64 | white window with somebody behind it |
| `6.3` | 160, 64 | 32×64 | red tower block |
| `6.4` | 128, 64 | 32×64 | grey tower block |
| `6.5` | 192, 64 | 64×64 | yellow narrow road sign |
| `6.6` | 192, 0 | 64×64 | grey dip in the road sign |
| `6.7` | 128, 0 | 64×64 | no entry sign |
| `6.8` | 0, 0 | 64×64 | white window, empty |
| `6.9` | 64, 0 | 64×64 | weathered planks |
| `6.10` | 0, 128 | 128×128 | stone wall, dirty concrete with a round lamp and with a grille |
| `6.11` | 128, 192 | 128×64 | dirty concrete with pipes |
| `7.0` | 0, 0 | 64×128 | falling water |
| `7.1` | 64, 128 | 192×128 | supermarket front, billboard for hot dogs, red front of a casino |
| `7.2` | 64, 64 | 192×64 | pale wall with dark windows |
| `7.3` | 128, 0 | 128×64 | dark hills over a lake |
| `7.4` | 64, 0 | 64×64 | dark waterfall |
| `7.5` | 0, 128 | 64×128 | dirty snow |
| `10.0` | 0, 0 | 256×256 | trees and an apartment block; road with its lines, sand, chequered line |
| `11.0` | 0, 0 | 256×256 | the same picture as in `GR1` |
| `12.0` | 0, 64 | 128×64 | dark hills over a lake |
| `12.1` | 128, 0 | 128×64 | city skyline by day |
| `12.2` | 0, 0 | 128×64 | pale hills with pines |
| `12.3` | 128, 64 | 128×192 | sand hill with bushes, and an empty rest |
| `12.4` | 0, 128 | 128×128 | red rocks and two tower blocks |

### `MC1` Night Flight

Pages `CW/LOCMC/MC1.TRK`: 1240 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `036fef4150cc670e` | 8 |
| 2 | `2f51ebac5abfdb31` | 8 |
| 3 | `9ac569c441cf3be4` | 6 |
| 4 | `3512affb278deada` | 5 |
| 5 | `3c2ec6c7a9ad5c23` | 11 |
| 6 | `a7d0e669b4d9fc3a` | 11 |
| 7 | `54d76d61c9582177` | 15 |
| 9 | `9c1dfcf09fb42105` | 29 |
| 10 | `8fe98eee3bb436fd` | 1 |
| 11 | `24468e4287bd46ef` | 1 |
| 12 | `a65c3ba0fc71e0dd` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 152, 0 | 104×128 | billboard of a snowmobile game |
| `1.1` | 0, 128 | 32×16 | dark edge, two halves |
| `1.2` | 64, 128 | 32×16 | dark edge, two halves |
| `1.3` | 32, 0 | 32×144 | tower block by night |
| `1.4` | 0, 144 | 96×112 | billboard of a basketball game |
| `1.5` | 96, 128 | 160×128 | row of round lamps, concrete slabs, black and yellow edge |
| `1.6` | 0, 0 | 32×128 | wooden steps |
| `1.7` | 64, 0 | 88×128 | factory wall with two rows of windows |
| `2.0` | 168, 0 | 88×224 | office block of glass |
| `2.1` | 0, 144 | 168×112 | grey wall with a neon sign, and half of a car park sign |
| `2.2` | 168, 224 | 24×32 | other half of the car park sign |
| `2.3` | 192, 224 | 64×32 | end of a green road sign and a grey patch |
| `2.4` | 88, 0 | 80×128 | four green road signs, lying on their side, and lit windows |
| `2.5` | 0, 128 | 112×16 | neon signs of a hotel and a lender, mirrored |
| `2.6` | 0, 0 | 88×128 | brick wall over concrete |
| `2.7` | 112, 128 | 56×16 | blank, and a piece of sky |
| `3.0` | 128, 112 | 128×144 | old stone building by night |
| `3.1` | 120, 44 | 8×212 | edge of the next region |
| `3.2` | 0, 0 | 120×256 | pipe, black and yellow barrier, old building with few lit windows |
| `3.3` | 168, 0 | 88×112 | sign of the second level of a car park and chequer plate |
| `3.4` | 128, 44 | 40×68 | signs of the first level and the exit |
| `3.5` | 120, 0 | 48×44 | stop sign |
| `4.0` | 160, 0 | 96×128 | night sky with stars |
| `4.1` | 160, 128 | 96×32 | girders and a corrugated barrier |
| `4.2` | 128, 0 | 32×160 | yellow lamp, bump sign and the joint of a fence |
| `4.3` | 0, 0 | 128×160 | office block by night and wire fence |
| `4.4` | 0, 160 | 256×96 | wooden hoarding with torn posters, graffiti and a red and white bar |
| `5.0` | 32, 192 | 32×64 | yellow lamp |
| `5.1` | 96, 192 | 32×64 | blue lamp |
| `5.2` | 64, 192 | 32×64 | two white lamps |
| `5.3` | 64, 144 | 100×48 | no entry sign, lying on its side, and a girder |
| `5.4` | 0, 192 | 32×64 | asphalt |
| `5.5` | 0, 0 | 64×192 | old building with tall windows |
| `5.6` | 128, 192 | 128×64 | asphalt with a light edge |
| `5.7` | 128, 64 | 128×80 | road with kerb |
| `5.8` | 64, 0 | 192×64 | brick pavement, kerb and road |
| `5.9` | 164, 144 | 92×48 | road with kerb |
| `5.10` | 64, 64 | 64×80 | dark boards with sparks, an orange patch, a steel roller and a green strip |
| `6.0` | 0, 0 | 56×88 | steel grating |
| `6.1` | 192, 0 | 64×160 | pale concrete lit from below |
| `6.2` | 128, 0 | 64×256 | concrete blocks lit from below, and a drain |
| `6.3` | 56, 0 | 40×64 | brown tiles |
| `6.4` | 0, 88 | 64×168 | graffiti, and green road signs lying on their side |
| `6.5` | 64, 88 | 64×168 | yellow lamp over a tunnel wall |
| `6.6` | 192, 160 | 64×48 | dark roller door |
| `6.7` | 56, 64 | 48×24 | yellow sign with two arrows |
| `6.8` | 192, 208 | 64×48 | steel tube |
| `6.9` | 104, 64 | 24×24 | blank |
| `6.10` | 96, 0 | 32×64 | green neon sign |
| `7.0` | 0, 96 | 64×40 | black and yellow chevrons |
| `7.1` | 120, 192 | 72×64 | iron railing |
| `7.2` | 0, 168 | 64×88 | iron railing with ornaments |
| `7.3` | 64, 200 | 56×56 | iron railing, next piece |
| `7.4` | 0, 136 | 64×32 | red and white chevrons |
| `7.5` | 64, 64 | 104×128 | old concrete wall and a wire fence |
| `7.6` | 168, 64 | 8×128 | parts of four white road signs |
| `7.7` | 192, 192 | 64×16 | blank |
| `7.8` | 176, 0 | 80×192 | the rest of them, with road works, no U-turn, road closed, no parking |
| `7.9` | 0, 0 | 48×96 | green road sign to the city hall, lying on its side |
| `7.10` | 112, 0 | 64×64 | crazy paving |
| `7.11` | 48, 0 | 64×64 | pavement |
| `7.12` | 192, 208 | 64×48 | girders |
| `7.13` | 48, 64 | 16×32 | dark edge |
| `7.14` | 64, 192 | 56×8 | dark edge |
| `10.0` | 0, 0 | 256×256 | road by night with its lines and chequered line; blue light; dark slats; container |
| `11.0` | 0, 0 | 256×256 | skyline by night, two strips |
| `12.0` | 0, 0 | 256×256 | lit windows of a station, blurred lights of a city, a brick tower by night |

### `MC2` Urban Decay

Pages `CW/LOCMC/MC2.TRK`: 1151 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `e06e70eb5d0d9542` | 10 |
| 2 | `ec6bc3f5dbeede25` | 6 |
| 3 | `aad743d3bd2109a6` | 4 |
| 4 | `72a497224708debf` | 13 |
| 5 | `013196cccff8b0aa` | 13 |
| 6 | `044e23d94855965d` | 11 |
| 7 | `d9eed6366665e709` | 15 |
| 9 | `b4e0620d58cda459` | 31 |
| 10 | `9ae163714aeef3d8` | 1 |
| 11 | `24468e4287bd46ef` | 1 |
| 12 | `aca81e1785d0baf2` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 120, 80 | 136×48 | no entry sign, lying on its side, a girder and a green strip |
| `1.1` | 48, 200 | 48×56 | tiled wall lit from above |
| `1.2` | 120, 0 | 136×80 | rows of yellow lights, blurred |
| `1.3` | 0, 112 | 96×88 | dark platform wall with a cornice |
| `1.4` | 0, 0 | 64×112 | tower block by night |
| `1.5` | 0, 200 | 48×56 | green moss |
| `1.6` | 64, 0 | 56×112 | broken windows and a grating |
| `1.7` | 128, 128 | 128×128 | concrete slabs with a black and yellow edge |
| `1.8` | 96, 128 | 32×128 | row of round lamps |
| `1.9` | 96, 112 | 24×16 | dark edge |
| `2.0` | 0, 128 | 96×116 | billboard of a game about a police robot |
| `2.1` | 88, 0 | 80×128 | night sky with stars |
| `2.2` | 0, 0 | 88×128 | brick wall over concrete |
| `2.3` | 96, 128 | 72×128 | office block of glass, ground floor |
| `2.4` | 168, 0 | 88×256 | office block of glass |
| `2.5` | 0, 244 | 96×12 | blank |
| `3.0` | 0, 112 | 128×144 | shop front of a loft, and the edge of a tower |
| `3.1` | 0, 0 | 136×112 | office block by night |
| `3.2` | 128, 112 | 128×144 | old stone building by night |
| `3.3` | 136, 0 | 120×112 | yellow warehouse with old windows |
| `4.0` | 0, 104 | 152×24 | two red name plates |
| `4.1` | 128, 128 | 64×32 | girders |
| `4.2` | 160, 0 | 96×128 | green tree by night |
| `4.3` | 0, 128 | 128×32 | wire fence |
| `4.4` | 152, 104 | 8×24 | edge |
| `4.5` | 192, 128 | 64×32 | corrugated barrier |
| `4.6` | 64, 224 | 120×32 | pipe, and a black and yellow barrier |
| `4.7` | 128, 0 | 32×8 | side of an underground train |
| `4.8` | 0, 224 | 64×32 | no left turn sign |
| `4.9` | 0, 160 | 256×64 | six white road signs |
| `4.10` | 184, 224 | 72×32 | two yellow road signs |
| `4.11` | 128, 8 | 32×96 | side of an underground train |
| `4.12` | 0, 0 | 128×104 | windows of an underground train |
| `5.0` | 32, 192 | 32×64 | yellow lamp |
| `5.1` | 64, 192 | 32×64 | two white lamps |
| `5.2` | 0, 192 | 32×64 | road closed sign, lying on its side |
| `5.3` | 0, 0 | 64×76 | billboard of a basketball game |
| `5.4` | 64, 0 | 128×64 | brick pavement and kerb |
| `5.5` | 128, 64 | 64×64 | paving of many small stones |
| `5.6` | 0, 76 | 128×52 | pipes on a dark wall |
| `5.7` | 64, 64 | 64×12 | blank |
| `5.8` | 128, 128 | 64×64 | pavement with kerb |
| `5.9` | 192, 0 | 64×104 | office block by night, far away |
| `5.10` | 192, 104 | 64×88 | asphalt |
| `5.11` | 96, 192 | 160×64 | platform wall with posters and letters |
| `5.12` | 0, 128 | 128×64 | pale concrete |
| `6.0` | 0, 0 | 56×88 | steel grating |
| `6.1` | 192, 0 | 64×160 | pale concrete lit from below |
| `6.2` | 128, 0 | 64×256 | old building with tall windows, and a yellow wall with windows |
| `6.3` | 96, 0 | 32×88 | yellow road sign for a shift of lanes |
| `6.4` | 56, 64 | 40×24 | yellow sign with two arrows |
| `6.5` | 56, 0 | 40×64 | brown tiles |
| `6.6` | 64, 88 | 64×168 | yellow lamp over a tunnel wall |
| `6.7` | 208, 160 | 48×48 | dark roller door |
| `6.8` | 0, 88 | 64×168 | piece of a billboard, blue windows, dark brick |
| `6.9` | 192, 208 | 64×48 | steel tube |
| `6.10` | 192, 160 | 16×48 | dark edge |
| `7.0` | 0, 96 | 64×40 | black and yellow chevrons |
| `7.1` | 120, 192 | 72×64 | iron railing |
| `7.2` | 0, 168 | 64×88 | iron railing with ornaments |
| `7.3` | 64, 200 | 56×56 | iron railing, next piece |
| `7.4` | 0, 136 | 64×32 | red and white chevrons |
| `7.5` | 64, 64 | 104×128 | old concrete wall and a wire fence |
| `7.6` | 0, 0 | 48×96 | grey wall with a small window |
| `7.7` | 176, 0 | 80×192 | grey wall with barred windows |
| `7.8` | 192, 208 | 64×48 | three warning labels |
| `7.9` | 112, 0 | 64×64 | crazy paving |
| `7.10` | 48, 0 | 64×64 | green pavement |
| `7.11` | 192, 192 | 64×16 | edge of concrete |
| `7.12` | 168, 64 | 8×128 | blank |
| `7.13` | 64, 192 | 56×8 | dark edge |
| `7.14` | 48, 64 | 16×32 | blank |
| `10.0` | 0, 0 | 256×256 | road by night with its lines and chequered line; containers; blue light; windows of a train |
| `11.0` | 0, 0 | 256×256 | the same picture as in `MC1` |
| `12.0` | 0, 0 | 256×256 | lit windows of a station, blurred lights of a city, an old building by night |

### `MC3` Ship Shape

Pages `CW/LOCMC/MC3.TRK`: 941 texture records, 1 of them move (in `4.0`).

| Page | Pack name | Regions |
|---|---|---|
| 1 | `07a673140a05548a` | 12 |
| 2 | `c8411f7e113cdb00` | 5 |
| 3 | `a4eb97736a9e1dde` | 4 |
| 4 | `af379ccfc887d0d5` | 18 |
| 5 | `1aa444a6f60aabe9` | 8 |
| 6 | `8cf58c842a02a806` | 12 |
| 7 | `ca47604029dd6370` | 17 |
| 9 | `89c63c639b9b2f39` | 33 |
| 10 | `5d25da66a3786c07` | 1 |
| 11 | `175ab51c1ce44ef1` | 1 |
| 12 | `c1b8d27b75691795` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 0, 112 | 64×32 | two girders |
| `1.1` | 152, 0 | 104×128 | blue and red containers, stacked |
| `1.2` | 48, 200 | 16×8 | sign of a depot, in parts |
| `1.3` | 0, 144 | 64×56 | blank |
| `1.4` | 0, 0 | 64×112 | tower block by night |
| `1.5` | 48, 232 | 48×24 | yellow sign with two arrows |
| `1.6` | 0, 200 | 48×56 | green moss |
| `1.7` | 96, 128 | 160×128 | row of round lamps, concrete slabs, black and yellow edge |
| `1.8` | 64, 0 | 88×128 | grey factory wall with two rows of windows |
| `1.9` | 48, 208 | 16×20 | sign of a depot, in parts |
| `1.10` | 64, 128 | 32×100 | green neon numbers of three piers |
| `1.11` | 48, 228 | 48×4 | edge |
| `2.0` | 0, 128 | 88×128 | pale concrete lit from below |
| `2.1` | 88, 128 | 80×128 | office block of glass, ground floor |
| `2.2` | 168, 0 | 88×256 | office block of glass |
| `2.3` | 88, 0 | 80×128 | green road signs, lying on their side |
| `2.4` | 0, 0 | 88×128 | brick wall over concrete |
| `3.0` | 128, 112 | 128×144 | old stone building by night |
| `3.1` | 0, 112 | 128×144 | shop front of a loft, and the edge of a tower |
| `3.2` | 0, 0 | 136×112 | office block by night |
| `3.3` | 136, 0 | 120×112 | yellow warehouse with old windows |
| `4.0` | 0, 160 | 56×28 | dark water |
| `4.1` | 0, 188 | 56×36 | side of a cabin |
| `4.2` | 128, 64 | 32×64 | dark foliage and a hedge, in two parts |
| `4.3` | 160, 0 | 96×128 | dark foliage and a hedge, in two parts |
| `4.4` | 120, 184 | 64×40 | corrugated metal |
| `4.5` | 56, 160 | 64×64 | chequer plate |
| `4.6` | 64, 224 | 120×32 | pipe, and a black and yellow barrier |
| `4.7` | 128, 0 | 32×64 | yellow lamp |
| `4.8` | 184, 128 | 64×64 | full moon |
| `4.9` | 184, 192 | 64×64 | rust |
| `4.10` | 0, 96 | 128×64 | corrugated barrier with a height sign, and a wire fence |
| `4.11` | 144, 128 | 40×48 | white sign for a fork |
| `4.12` | 0, 0 | 128×96 | six road signs |
| `4.13` | 0, 224 | 64×32 | splashes of water |
| `4.14` | 144, 176 | 40×8 | blank |
| `4.15` | 120, 160 | 8×24 | blank |
| `4.16` | 128, 128 | 16×56 | blank |
| `4.17` | 248, 128 | 8×128 | blank |
| `5.0` | 96, 216 | 160×40 | row of green and brown containers |
| `5.1` | 64, 192 | 32×64 | two white lamps |
| `5.2` | 0, 0 | 64×256 | old building with tall windows, and a dirty wall |
| `5.3` | 64, 0 | 192×64 | brick pavement, kerb and parking places |
| `5.4` | 64, 64 | 64×100 | billboard of a cruise, lying on its side |
| `5.5` | 128, 64 | 128×152 | orange and red containers, stacked |
| `5.6` | 64, 164 | 64×28 | end of a green road sign |
| `5.7` | 96, 192 | 32×24 | blank |
| `6.0` | 0, 0 | 56×88 | steel grating |
| `6.1` | 192, 0 | 64×160 | pale concrete lit from below |
| `6.2` | 0, 88 | 64×168 | green road signs to the port, lying on their side |
| `6.3` | 128, 88 | 64×168 | billboards of a basketball game and of a game about a police robot |
| `6.4` | 56, 0 | 40×64 | brown tiles |
| `6.5` | 96, 64 | 64×24 | blank |
| `6.6` | 160, 0 | 32×88 | blank |
| `6.7` | 64, 88 | 64×168 | yellow lamp over a tunnel wall |
| `6.8` | 192, 160 | 64×48 | dark roller door |
| `6.9` | 96, 0 | 64×64 | cardboard boxes |
| `6.10` | 192, 208 | 64×48 | steel tube |
| `6.11` | 56, 64 | 40×24 | blank |
| `7.0` | 0, 96 | 64×40 | black and yellow chevrons |
| `7.1` | 120, 192 | 72×64 | iron railing |
| `7.2` | 0, 168 | 64×88 | iron railing with ornaments |
| `7.3` | 64, 200 | 56×56 | iron railing, next piece |
| `7.4` | 176, 0 | 80×64 | two green road signs to the port |
| `7.5` | 0, 136 | 64×32 | red and white chevrons |
| `7.6` | 64, 64 | 192×48 | old concrete wall, upper part, and paving of many small stones |
| `7.7` | 64, 112 | 104×80 | the same wall, lower part, and a wire fence |
| `7.8` | 0, 0 | 48×96 | green road sign to the city hall, lying on its side |
| `7.9` | 48, 64 | 16×15 | red lamp |
| `7.10` | 112, 0 | 64×64 | crazy paving |
| `7.11` | 48, 0 | 64×64 | green pavement |
| `7.12` | 168, 136 | 88×56 | pale concrete |
| `7.13` | 168, 112 | 88×24 | blue neon sign of the port |
| `7.14` | 192, 192 | 64×64 | letters and the back of a lorry |
| `7.15` | 64, 192 | 56×8 | blank |
| `7.16` | 48, 79 | 16×17 | blank |
| `10.0` | 0, 0 | 256×256 | road by night with its lines and chequered line; blue light; six road signs |
| `11.0` | 0, 0 | 256×256 | skyline by night, without the lights of `MC1` |
| `12.0` | 0, 0 | 256×256 | lit windows of a station, blurred lights of a city, a glass tower by night |

### `SE1` Fowl Play

Pages `CW/LOCSE/SE1.TRK`: 918 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `8247e4da5f71b898` | 12 |
| 2 | `953e711e05499ac4` | 5 |
| 3 | `0fb6061da874bb8a` | 8 |
| 4 | `5b11bed2965a7899` | 15 |
| 5 | `7d6675299ca7493d` | 6 |
| 6 | `3cefe8f66e23e4d3` | 4 |
| 7 | `49c991d73698c0cf` | 11 |
| 9 | `4f5fee9196e7e80e` | 30 |
| 10 | `0431a85b71ff5e2f` | 1 |
| 11 | `b0d1d4ba23de9a39` | 1 |
| 12 | `611f56fb35fafc61` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 0, 0 | 64×64 | wooden gate with a cross of white boards |
| `1.1` | 0, 192 | 64×64 | side of a shack |
| `1.2` | 64, 128 | 64×128 | privy with a moon cut in the door |
| `1.3` | 0, 64 | 128×64 | weathered boards |
| `1.4` | 224, 32 | 32×32 | round hole in boards |
| `1.5` | 128, 192 | 128×64 | front of a shack with door and window |
| `1.6` | 0, 128 | 64×64 | corrugated metal |
| `1.7` | 128, 128 | 128×64 | wooden shingles |
| `1.8` | 128, 112 | 128×16 | board with a metal edge |
| `1.9` | 64, 0 | 160×64 | white two-storey farmhouse |
| `1.10` | 128, 64 | 128×48 | roof truss |
| `1.11` | 224, 0 | 32×32 | filler |
| `2.0` | 0, 0 | 128×96 | red earth with grass below |
| `2.1` | 0, 128 | 128×128 | red earth between grass |
| `2.2` | 128, 0 | 128×128 | bushes on red earth |
| `2.3` | 0, 96 | 128×32 | row of bushes in autumn colours |
| `2.4` | 128, 128 | 128×128 | grass |
| `3.0` | 192, 192 | 64×64 | red barn wall with two windows |
| `3.1` | 0, 128 | 192×128 | red barn front with a sliding door |
| `3.2` | 0, 0 | 128×96 | hens in their boxes |
| `3.3` | 0, 96 | 64×32 | rail fence |
| `3.4` | 192, 128 | 64×64 | rusty corrugated metal |
| `3.5` | 128, 0 | 64×128 | ladder of a silo |
| `3.6` | 64, 96 | 64×32 | straw |
| `3.7` | 192, 0 | 64×128 | banjo |
| `4.0` | 0, 128 | 128×96 | wire in a wooden frame |
| `4.1` | 64, 64 | 32×32 | small tractor wheel |
| `4.2` | 128, 64 | 128×64 | tractor engine |
| `4.3` | 192, 128 | 64×64 | rusty wheel rim |
| `4.4` | 32, 224 | 96×32 | rusty truss |
| `4.5` | 0, 0 | 128×32 | wooden sign of the farm |
| `4.6` | 0, 64 | 64×64 | large tractor wheel |
| `4.7` | 64, 96 | 32×32 | tractor part, dark |
| `4.8` | 96, 64 | 32×64 | green radiator grille |
| `4.9` | 192, 192 | 64×64 | worn metal |
| `4.10` | 0, 224 | 32×32 | dark boards |
| `4.11` | 128, 128 | 64×64 | steering wheel |
| `4.12` | 0, 32 | 128×32 | filler |
| `4.13` | 128, 0 | 128×64 | filler |
| `4.14` | 128, 192 | 64×64 | filler |
| `5.0` | 128, 128 | 64×64 | earth with a bush in the corner |
| `5.1` | 192, 128 | 64×64 | the same, other corner |
| `5.2` | 0, 0 | 128×128 | red earth |
| `5.3` | 128, 0 | 128×128 | ploughed patch on red earth |
| `5.4` | 128, 192 | 128×64 | filler |
| `5.5` | 0, 128 | 128×128 | filler |
| `6.0` | 0, 192 | 128×64 | red earth |
| `6.1` | 0, 0 | 128×128 | stone wall |
| `6.2` | 128, 0 | 128×256 | wall of a tunnel with lamps |
| `6.3` | 0, 128 | 128×64 | bushes on red earth |
| `7.0` | 64, 0 | 64×64 | three leafy trees |
| `7.1` | 128, 128 | 128×64 | wood with bushes in front |
| `7.2` | 0, 64 | 128×64 | wood with pale trunks |
| `7.3` | 224, 32 | 32×32 | bush |
| `7.4` | 224, 0 | 32×32 | small tree in autumn colours |
| `7.5` | 128, 64 | 128×64 | dark wood |
| `7.6` | 192, 0 | 32×64 | fir tree |
| `7.7` | 128, 192 | 128×64 | maize |
| `7.8` | 0, 0 | 64×64 | three leafy trees |
| `7.9` | 0, 128 | 128×128 | red earth bank |
| `7.10` | 128, 0 | 64×64 | three leafy trees |
| `10.0` | 0, 0 | 256×256 | country road: lines, grass and earth edges, chequered line; concrete barrier |
| `11.0` | 0, 0 | 256×256 | green hills; two clouds |
| `12.0` | 0, 0 | 256×256 | tree tops from above, and filler |

### `SE2` Crawdad Crossing

Pages `CW/LOCSE/SE2.TRK`: 1601 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `c39693bb4edbf397` | 5 |
| 2 | `09fb0a7111c39595` | 6 |
| 3 | `c1e05e327d44e033` | 17 |
| 4 | `814c8dd2290e2ac1` | 12 |
| 5 | `1e0715c4cfcbd960` | 8 |
| 6 | `4345479ecdf7088e` | 6 |
| 7 | `c7f3d2b2e79401b9` | 17 |
| 9 | `82dc9c6c0abb47ca` | 30 |
| 10 | `f3eb66f4b3afb9e1` | 1 |
| 11 | `653029129cf0ab1d` | 1 |
| 12 | `8f6955bf94ec2325` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 0, 128 | 128×64 | railway track in gravel |
| `1.1` | 0, 192 | 128×64 | boarded fence |
| `1.2` | 128, 128 | 128×128 | edge from gravel to earth and mud |
| `1.3` | 0, 0 | 128×128 | red earth |
| `1.4` | 128, 0 | 128×128 | ploughed patch on red earth |
| `2.0` | 0, 0 | 128×64 | grass on red earth, and grass |
| `2.1` | 0, 128 | 128×128 | red earth between grass |
| `2.2` | 128, 0 | 128×128 | bushes on red earth |
| `2.3` | 0, 96 | 128×32 | row of bushes in autumn colours |
| `2.4` | 128, 128 | 128×128 | grass |
| `2.5` | 0, 64 | 128×32 | filler |
| `3.0` | 192, 128 | 64×128 | pale concrete |
| `3.1` | 64, 128 | 64×32 | sign of a level crossing |
| `3.2` | 64, 224 | 128×32 | barrier with red and yellow chevrons |
| `3.3` | 0, 192 | 64×64 | metal panels |
| `3.4` | 192, 64 | 64×64 | two wires |
| `3.5` | 64, 192 | 128×32 | concrete barrier |
| `3.6` | 64, 64 | 64×64 | rusty corrugated metal |
| `3.7` | 0, 128 | 64×64 | wooden gate with a cross of white boards |
| `3.8` | 160, 128 | 32×32 | dark patch |
| `3.9` | 0, 64 | 64×64 | white brick |
| `3.10` | 64, 160 | 128×32 | concrete barrier |
| `3.11` | 64, 32 | 64×32 | red shutter |
| `3.12` | 128, 64 | 64×64 | corrugated metal |
| `3.13` | 128, 32 | 128×32 | rusty girder |
| `3.14` | 0, 0 | 256×32 | bridge rail |
| `3.15` | 0, 32 | 64×32 | filler |
| `3.16` | 128, 128 | 32×32 | filler |
| `4.0` | 0, 128 | 64×64 | red brick houses with pale windows |
| `4.1` | 128, 64 | 64×64 | house with an awning |
| `4.2` | 192, 64 | 64×64 | dark brick |
| `4.3` | 128, 192 | 64×64 | dark brick house |
| `4.4` | 192, 128 | 64×128 | house with arched windows |
| `4.5` | 0, 64 | 64×64 | brick wall with a window |
| `4.6` | 0, 0 | 256×64 | long brick wall with pipes and a shutter |
| `4.7` | 64, 128 | 64×64 | cream house |
| `4.8` | 64, 64 | 64×64 | dark shop front |
| `4.9` | 0, 192 | 64×64 | red brick houses with pale windows |
| `4.10` | 128, 128 | 64×64 | grey house |
| `4.11` | 64, 192 | 64×64 | dark office front |
| `5.0` | 0, 128 | 96×64 | green sign with the name of the town |
| `5.1` | 0, 224 | 64×32 | rail fence |
| `5.2` | 0, 0 | 256×128 | boulders with bushes |
| `5.3` | 0, 192 | 64×32 | white picket fence |
| `5.4` | 64, 224 | 64×32 | straw |
| `5.5` | 128, 128 | 128×128 | grass between rocks |
| `5.6` | 96, 128 | 32×64 | blue doors of a privy or cabin |
| `5.7` | 64, 192 | 64×32 | blue doors of a privy or cabin |
| `6.0` | 128, 0 | 128×128 | filler |
| `6.1` | 128, 192 | 128×64 | asphalt with two rails |
| `6.2` | 0, 128 | 128×64 | grass |
| `6.3` | 0, 192 | 128×64 | bushes on earth |
| `6.4` | 128, 128 | 128×64 | filler |
| `6.5` | 0, 0 | 128×128 | tree tops from above |
| `7.0` | 64, 0 | 64×64 | three leafy trees |
| `7.1` | 128, 128 | 128×64 | wood with bushes in front |
| `7.2` | 0, 64 | 128×64 | wood with pale trunks |
| `7.3` | 224, 32 | 32×32 | bush |
| `7.4` | 0, 192 | 128×32 | parts of a goods wagon: roof edge, windows, side, ladder |
| `7.5` | 224, 0 | 32×32 | small tree in autumn colours |
| `7.6` | 192, 224 | 32×32 | crate |
| `7.7` | 0, 224 | 128×32 | parts of a goods wagon: roof edge, windows, side, ladder |
| `7.8` | 128, 64 | 128×64 | dark wood |
| `7.9` | 192, 0 | 32×64 | fir tree |
| `7.10` | 224, 224 | 32×32 | corrugated metal |
| `7.11` | 0, 0 | 64×64 | three leafy trees |
| `7.12` | 192, 192 | 64×24 | wheels of a wagon |
| `7.13` | 0, 128 | 128×64 | parts of a goods wagon: roof edge, windows, side, ladder |
| `7.14` | 128, 192 | 64×64 | parts of a goods wagon: roof edge, windows, side, ladder |
| `7.15` | 128, 0 | 64×64 | three leafy trees |
| `7.16` | 192, 216 | 64×8 | filler |
| `10.0` | 0, 0 | 256×256 | country road: the same, with a level crossing of gravel |
| `11.0` | 0, 0 | 256×256 | green hills; clouds on a blue sky; skyline by day |
| `12.0` | 0, 0 | 256×256 | filler, the page is not used |

### `SE3` Hog Hollow

Pages `CW/LOCSE/SE3.TRK`: 1459 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `b95f7a98faf907bb` | 13 |
| 2 | `82a83459ea582d95` | 5 |
| 3 | `fa78d5cd175e8d42` | 15 |
| 4 | `accc42a91885d97e` | 17 |
| 5 | `6b63b758159a33f8` | 10 |
| 6 | `1f8094bcc1a8aec1` | 9 |
| 7 | `9ea2ea4f1d352200` | 12 |
| 9 | `99165546d0185a50` | 30 |
| 10 | `0241960d6a5fdd00` | 1 |
| 11 | `e4a8ef8039d66e67` | 1 |
| 12 | `3104f80f1365a406` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 192, 0 | 64×64 | red brick house |
| `1.1` | 64, 192 | 128×64 | red barn wall with two windows |
| `1.2` | 64, 128 | 64×64 | rusty corrugated metal |
| `1.3` | 128, 128 | 64×32 | dark roof |
| `1.4` | 128, 160 | 64×32 | corrugated metal |
| `1.5` | 192, 128 | 32×64 | dark brick |
| `1.6` | 0, 192 | 64×64 | weathered boards |
| `1.7` | 192, 192 | 64×64 | boarded fence |
| `1.8` | 224, 128 | 32×64 | white house wall with window and door |
| `1.9` | 192, 64 | 64×64 | house with an awning over a dark shop |
| `1.10` | 0, 128 | 64×64 | brown shutter |
| `1.11` | 0, 0 | 192×64 | white house with bunting |
| `1.12` | 0, 64 | 192×64 | pink house with bunting |
| `2.0` | 0, 128 | 128×128 | red earth between grass |
| `2.1` | 0, 0 | 128×64 | blue house with bunting |
| `2.2` | 0, 64 | 128×64 | green house with bunting |
| `2.3` | 128, 128 | 128×128 | grass |
| `2.4` | 128, 0 | 128×128 | bushes on red earth |
| `3.0` | 128, 192 | 128×64 | pale bushes |
| `3.1` | 128, 128 | 128×64 | yellow sign of a petrol station |
| `3.2` | 0, 128 | 128×64 | green road sign to the town |
| `3.3` | 64, 0 | 32×32 | crate |
| `3.4` | 64, 32 | 32×32 | dark slats |
| `3.5` | 0, 0 | 64×48 | group of pigs |
| `3.6` | 128, 64 | 64×64 | grass on earth |
| `3.7` | 0, 64 | 128×64 | churned earth |
| `3.8` | 96, 0 | 32×64 | petrol pump |
| `3.9` | 128, 32 | 64×32 | steel truss |
| `3.10` | 128, 0 | 64×24 | bunting |
| `3.11` | 0, 192 | 128×64 | dark bushes |
| `3.12` | 192, 0 | 64×128 | wall of a tunnel with a lamp |
| `3.13` | 128, 24 | 64×8 | filler |
| `3.14` | 0, 48 | 64×16 | filler |
| `4.0` | 128, 224 | 128×32 | steel guard rail |
| `4.1` | 128, 0 | 128×32 | blue name of a shop |
| `4.2` | 64, 224 | 64×32 | rail fence |
| `4.3` | 128, 192 | 128×32 | concrete barrier |
| `4.4` | 64, 0 | 64×64 | witch who flew into a wall |
| `4.5` | 64, 192 | 64×32 | white picket fence |
| `4.6` | 64, 64 | 64×32 | black and grey weave |
| `4.7` | 0, 160 | 64×32 | red |
| `4.8` | 0, 128 | 64×32 | black |
| `4.9` | 0, 192 | 64×64 | crazy paving |
| `4.10` | 128, 32 | 128×64 | pale concrete |
| `4.11` | 64, 96 | 64×32 | white rail fence |
| `4.12` | 64, 128 | 64×64 | dark roof tiles |
| `4.13` | 0, 0 | 64×128 | pale wall with two blue doors |
| `4.14` | 128, 160 | 128×32 | concrete barrier |
| `4.15` | 128, 128 | 128×32 | concrete barrier |
| `4.16` | 128, 96 | 128×32 | barrier with red and yellow chevrons |
| `5.0` | 0, 64 | 192×64 | straw house with door and window |
| `5.1` | 0, 192 | 192×64 | brick house with door and window |
| `5.2` | 192, 96 | 64×96 | cartoon pig with an accordion |
| `5.3` | 128, 0 | 64×32 | dark boards |
| `5.4` | 192, 192 | 64×64 | head of a cartoon pig |
| `5.5` | 128, 32 | 64×32 | red curtain |
| `5.6` | 192, 0 | 64×96 | cartoon pig with a banjo |
| `5.7` | 0, 0 | 64×64 | wooden shingles |
| `5.8` | 0, 128 | 192×64 | green wooden house with door and window |
| `5.9` | 64, 0 | 64×64 | wooden gate with a cross of white boards |
| `6.0` | 0, 128 | 128×128 | red earth bank |
| `6.1` | 0, 64 | 64×32 | green name of a bank |
| `6.2` | 64, 64 | 64×64 | white sign of a closed park |
| `6.3` | 192, 160 | 64×96 | cartoon pig in blue overalls |
| `6.4` | 128, 0 | 128×64 | sign of the pig park |
| `6.5` | 0, 96 | 64×32 | red earth |
| `6.6` | 0, 0 | 128×64 | blue corduroy |
| `6.7` | 128, 64 | 128×96 | two cartoon pigs with long hair, one with an accordion |
| `6.8` | 128, 160 | 64×96 | cartoon pig in a yellow shirt |
| `7.0` | 64, 0 | 64×64 | three leafy trees |
| `7.1` | 128, 128 | 128×128 | tree tops from above |
| `7.2` | 0, 64 | 128×64 | wood with pale trunks |
| `7.3` | 224, 32 | 32×32 | bush |
| `7.4` | 0, 160 | 128×32 | tall grass |
| `7.5` | 0, 128 | 128×32 | row of bushes in autumn colours |
| `7.6` | 224, 0 | 32×32 | small tree in autumn colours |
| `7.7` | 128, 64 | 128×64 | dark wood |
| `7.8` | 0, 192 | 128×64 | maize |
| `7.9` | 192, 0 | 32×64 | fir tree |
| `7.10` | 0, 0 | 64×64 | three leafy trees |
| `7.11` | 128, 0 | 64×64 | three leafy trees |
| `10.0` | 0, 0 | 256×256 | country road: the same, with skid marks; sign of the pig park |
| `11.0` | 0, 0 | 256×256 | green hills; two clouds |
| `12.0` | 0, 0 | 256×256 | frame of a big wheel, the rest is filler |

### `BB1` Blast Off

Pages `CW/LOCBB/BB1.TRK`: 963 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `77cdeee624e82eed` | 3 |
| 2 | `35d55e2454475e7c` | 6 |
| 3 | `4bfa9f1539c593ea` | 2 |
| 4 | `20bd329a605270b8` | 15 |
| 5 | `ff112731ad9e8b25` | 10 |
| 6 | `42c3f480bb54e2a0` | 7 |
| 7 | `bcdd285e801a35d7` | 4 |
| 9 | `7d860802c7260a21` | 28 |
| 10 | `2e68208efa5c970a` | 1 |
| 11 | `97732311c94b9715` | 1 |
| 12 | `3ace2ad20bafb82b` | 3 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 0, 128 | 128×128 | asphalt with weeds |
| `1.1` | 0, 0 | 256×128 | edge of a road with dry grass and stones |
| `1.2` | 128, 128 | 128×128 | yellow grass |
| `2.0` | 0, 128 | 128×64 | black and white squares, clean and covered with sand |
| `2.1` | 0, 32 | 256×32 | road with tyre marks |
| `2.2` | 0, 64 | 256×64 | dry reeds |
| `2.3` | 0, 0 | 256×32 | road with a double yellow line |
| `2.4` | 0, 192 | 128×64 | dark water, and an empty rest |
| `2.5` | 128, 128 | 128×128 | dark grass |
| `3.0` | 0, 0 | 256×192 | edge from grass to sand |
| `3.1` | 0, 192 | 256×64 | edge from sand to road |
| `4.0` | 0, 128 | 64×64 | ochre wall with a small window, and an empty rest |
| `4.1` | 0, 64 | 128×64 | ochre wall with a door and a plaque |
| `4.2` | 192, 224 | 64×32 | concrete barrier |
| `4.3` | 0, 32 | 64×32 | wooden rail fence |
| `4.4` | 192, 160 | 64×64 | wire fence |
| `4.5` | 128, 128 | 64×64 | sign of a racing game |
| `4.6` | 64, 128 | 64×64 | billboard of a basketball game |
| `4.7` | 64, 0 | 64×32 | yellow chevrons |
| `4.8` | 0, 192 | 192×64 | long building with door and windows |
| `4.9` | 128, 0 | 128×64 | concrete panels |
| `4.10` | 192, 64 | 64×64 | concrete blocks |
| `4.11` | 128, 64 | 64×64 | steel door |
| `4.12` | 0, 0 | 64×32 | parapet |
| `4.13` | 192, 128 | 64×32 | empty |
| `4.14` | 64, 32 | 64×32 | empty |
| `5.0` | 128, 192 | 64×64 | bush |
| `5.1` | 192, 96 | 64×32 | empty |
| `5.2` | 0, 0 | 192×128 | palm tree, and half of it |
| `5.3` | 0, 128 | 128×64 | four green road signs |
| `5.4` | 128, 128 | 128×64 | red sign of an air base |
| `5.5` | 96, 192 | 32×64 | green glass |
| `5.6` | 64, 192 | 32×64 | steel tube |
| `5.7` | 192, 192 | 64×64 | blue sign of a reserved parking place |
| `5.8` | 192, 0 | 64×96 | billboard of a game about a police robot |
| `5.9` | 0, 192 | 64×64 | boards |
| `6.0` | 128, 128 | 64×64 | young tree |
| `6.1` | 0, 0 | 256×64 | bushes, five pieces |
| `6.2` | 192, 128 | 64×64 | tree in autumn colours |
| `6.3` | 0, 64 | 256×64 | row of bushes |
| `6.4` | 0, 128 | 128×128 | dusty ground with a grass edge |
| `6.5` | 128, 192 | 64×64 | dead tree |
| `6.6` | 192, 192 | 64×64 | tree over dry grass |
| `7.0` | 0, 128 | 256×64 | road edge: sand, bushes, asphalt |
| `7.1` | 0, 0 | 256×64 | road edge with stones |
| `7.2` | 0, 64 | 256×64 | road edge with grass |
| `7.3` | 0, 192 | 256×64 | road edge: grass and sand |
| `10.0` | 0, 0 | 256×256 | blue sky with clouds; wall with a flag |
| `11.0` | 0, 0 | 256×256 | white office building; rocket with its tower, near and far |
| `12.0` | 0, 0 | 256×64 | beach hotels |
| `12.1` | 0, 64 | 256×128 | sea with surf and beach |
| `12.2` | 0, 192 | 256×64 | towers and launch pads far away |

### `BB2` Rip Tide

Pages `CW/LOCBB/BB2.TRK`: 1252 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `ec46a7e3ef48efad` | 5 |
| 2 | `f4dde95282d65309` | 14 |
| 3 | `6d5911b7e97abc2f` | 16 |
| 4 | `e2092c299933c774` | 17 |
| 5 | `cd5817b31db7e81a` | 5 |
| 6 | `a663d2242be6f805` | 2 |
| 7 | `dfe9621d9722b743` | 1 |
| 9 | `408d105666809106` | 28 |
| 10 | `62c23dd5b1ea700e` | 1 |
| 11 | `14960521b44befd3` | 1 |
| 12 | `bebf3afd3fe384b0` | 3 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 192, 0 | 64×64 | word painted on the road before a crossing |
| `1.1` | 192, 128 | 64×128 | edge from asphalt to sand |
| `1.2` | 192, 64 | 64×64 | bricks covered with sand |
| `1.3` | 0, 0 | 192×128 | palm tree, and half of it |
| `1.4` | 0, 128 | 192×128 | sand with a red and white edge |
| `2.0` | 64, 128 | 64×128 | brick pavement with kerb and ramp |
| `2.1` | 0, 160 | 64×96 | wire fence and a steel sheet |
| `2.2` | 64, 96 | 64×32 | asphalt with a white line |
| `2.3` | 128, 224 | 64×32 | reddish pavement |
| `2.4` | 0, 0 | 256×48 | road with a double yellow line |
| `2.5` | 0, 64 | 64×64 | asphalt with a white line down |
| `2.6` | 0, 128 | 64×32 | concrete |
| `2.7` | 64, 64 | 64×32 | concrete barrier |
| `2.8` | 192, 192 | 64×64 | front of a restaurant on the pier |
| `2.9` | 128, 64 | 64×32 | blue railing |
| `2.10` | 192, 64 | 64×32 | yellow chevrons |
| `2.11` | 192, 96 | 64×96 | wooden rail fence and a white balustrade |
| `2.12` | 128, 96 | 64×128 | interlocking paving |
| `2.13` | 0, 48 | 256×16 | road edge |
| `3.0` | 192, 192 | 64×64 | yellow front with a red machine |
| `3.1` | 0, 0 | 64×64 | black and white squares |
| `3.2` | 0, 64 | 64×64 | sign of a racing game |
| `3.3` | 0, 192 | 96×64 | billboard of a game about a police robot, lying on its side |
| `3.4` | 128, 64 | 64×64 | grey house |
| `3.5` | 64, 64 | 64×64 | flag that welcomes racing fans |
| `3.6` | 192, 0 | 64×64 | shop with two round signs |
| `3.7` | 160, 128 | 32×64 | arched orange door |
| `3.8` | 64, 0 | 64×64 | billboard of a basketball game |
| `3.9` | 0, 128 | 32×64 | empty |
| `3.10` | 128, 128 | 32×64 | blue door with an awning |
| `3.11` | 32, 128 | 96×64 | pink house |
| `3.12` | 96, 192 | 96×64 | brown shop front |
| `3.13` | 128, 0 | 64×64 | brick house with a blue door |
| `3.14` | 192, 128 | 64×64 | brick house with a flower box |
| `3.15` | 192, 64 | 64×64 | brick house |
| `4.0` | 64, 192 | 64×64 | violet brick |
| `4.1` | 128, 64 | 128×64 | crowd |
| `4.2` | 128, 32 | 64×32 | dark brick |
| `4.3` | 192, 160 | 64×96 | white lattice |
| `4.4` | 128, 128 | 128×32 | three camper vans |
| `4.5` | 96, 128 | 32×64 | red boards and a piece of a sign |
| `4.6` | 0, 192 | 64×64 | light blue shop |
| `4.7` | 96, 64 | 32×64 | grey front with a window |
| `4.8` | 64, 0 | 64×32 | banners with the logo of the maker's sports games |
| `4.9` | 128, 0 | 64×32 | dry stone wall |
| `4.10` | 128, 160 | 64×96 | red and white striped tent |
| `4.11` | 192, 0 | 64×32 | banner of the racing series |
| `4.12` | 0, 64 | 96×64 | salmon shop front |
| `4.13` | 192, 32 | 64×32 | asphalt and sand |
| `4.14` | 0, 128 | 96×64 | white shop front |
| `4.15` | 0, 0 | 64×32 | banners with the logo of the maker's sports games |
| `4.16` | 0, 32 | 128×32 | banners with the logo of the maker's sports games |
| `5.0` | 0, 128 | 128×128 | two slender trees |
| `5.1` | 0, 0 | 256×128 | dark wood with pale trunks |
| `5.2` | 192, 192 | 64×64 | bush |
| `5.3` | 128, 128 | 128×64 | billboard of a basketball game, lying on its side |
| `5.4` | 128, 192 | 64×64 | top of a palm tree |
| `6.0` | 128, 0 | 128×256 | road between kerb and sand |
| `6.1` | 0, 0 | 128×256 | sand track between grass |
| `7.0` | 0, 0 | 256×256 | sand and grass: edge, grass, sand |
| `10.0` | 0, 0 | 256×256 | hotels and shops of the town with their signs; billboard of a boxing game |
| `11.0` | 0, 0 | 256×256 | palms; houses; large hotel of glass |
| `12.0` | 0, 192 | 256×64 | sand and grass |
| `12.1` | 0, 0 | 256×64 | beach hotels |
| `12.2` | 0, 64 | 256×128 | sea with surf and beach |

### `BB3` Dog Tired

Pages `CW/LOCBB/BB3.TRK`: 1233 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `22dfa34fc3c74a4b` | 6 |
| 2 | `edf7392c3ae5ef54` | 11 |
| 3 | `4bfa9f1539c593ea` | 2 |
| 4 | `f6c5dc21e4badaf2` | 16 |
| 5 | `0bca7b877f715800` | 6 |
| 6 | `6f2107ee8a4999e9` | 4 |
| 7 | `9dd57a775127c981` | 14 |
| 9 | `3cda79e15bc128f8` | 28 |
| 10 | `22b889d1226df5b5` | 1 |
| 11 | `60f5f6ab39eb2b80` | 1 |
| 12 | `ac7ab7e8a0f2b71e` | 3 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 192, 128 | 64×64 | word painted on the road before a crossing |
| `1.1` | 0, 192 | 128×64 | red earth between grass |
| `1.2` | 0, 0 | 256×128 | grass beside a road |
| `1.3` | 128, 192 | 128×64 | grass over a stony bank |
| `1.4` | 0, 128 | 128×64 | red earth |
| `1.5` | 128, 128 | 64×64 | hatched concrete |
| `2.0` | 0, 192 | 32×64 | dark water |
| `2.1` | 192, 64 | 64×32 | white shutter |
| `2.2` | 128, 64 | 64×64 | wire fence |
| `2.3` | 0, 32 | 256×32 | road with a double yellow line |
| `2.4` | 32, 192 | 96×64 | concrete with a grating |
| `2.5` | 0, 64 | 128×64 | brick pavement with kerb and its corner |
| `2.6` | 0, 128 | 64×64 | brick pavement with kerb and its corner |
| `2.7` | 0, 0 | 256×32 | road with a double yellow line |
| `2.8` | 192, 96 | 64×32 | wooden rail fence |
| `2.9` | 64, 128 | 64×64 | billboard of a basketball game |
| `2.10` | 128, 128 | 128×128 | sand with a red and white edge |
| `3.0` | 0, 0 | 256×192 | edge from grass to sand |
| `3.1` | 0, 192 | 256×64 | edge from sand to road |
| `4.0` | 64, 32 | 64×32 | end of a concrete barrier |
| `4.1` | 0, 64 | 64×64 | grass beside a road |
| `4.2` | 144, 128 | 112×64 | red and white striped tent |
| `4.3` | 64, 64 | 128×64 | crowd |
| `4.4` | 64, 128 | 80×64 | pink wall |
| `4.5` | 64, 192 | 64×64 | brown boards with a red door |
| `4.6` | 128, 192 | 64×64 | pink house with windows |
| `4.7` | 0, 192 | 64×64 | green wall with a window |
| `4.8` | 192, 192 | 32×64 | corrugated metal |
| `4.9` | 0, 128 | 64×64 | blue windows over a grey wall |
| `4.10` | 64, 0 | 64×32 | concrete barrier |
| `4.11` | 224, 192 | 32×64 | blue and yellow sign of a shop |
| `4.12` | 192, 64 | 64×64 | concrete blocks |
| `4.13` | 0, 32 | 64×32 | yellow chevrons |
| `4.14` | 128, 0 | 128×64 | banners of the maker's sports games and of the racing series |
| `4.15` | 0, 0 | 64×32 | banners of the maker's sports games and of the racing series |
| `5.0` | 64, 128 | 64×128 | two palm trees |
| `5.1` | 0, 0 | 256×128 | front of a stadium with coloured doors |
| `5.2` | 128, 192 | 64×64 | hedge behind a rail |
| `5.3` | 0, 128 | 64×128 | two palm trees |
| `5.4` | 128, 128 | 128×64 | red letters of the dog track on a frame |
| `5.5` | 192, 192 | 64×64 | steel scaffolding |
| `6.0` | 128, 128 | 128×64 | black and white squares, clean and covered with sand |
| `6.1` | 0, 0 | 256×128 | dark wood with pale trunks |
| `6.2` | 0, 128 | 128×128 | two slender trees |
| `6.3` | 128, 192 | 128×64 | grass beside a road |
| `7.0` | 96, 64 | 64×64 | concrete |
| `7.1` | 0, 224 | 64×32 | turquoise corrugated metal |
| `7.2` | 192, 0 | 64×64 | light blue shop |
| `7.3` | 64, 160 | 32×32 | red boards |
| `7.4` | 0, 192 | 64×32 | pink corrugated metal |
| `7.5` | 0, 64 | 96×96 | sand-coloured shop front |
| `7.6` | 0, 160 | 64×32 | white corrugated metal |
| `7.7` | 96, 128 | 160×64 | stone wall with a flag that welcomes racing fans |
| `7.8` | 192, 192 | 64×64 | stone wall |
| `7.9` | 128, 192 | 64×64 | edge of sand, grass and road |
| `7.10` | 96, 0 | 96×64 | salmon shop front |
| `7.11` | 0, 0 | 96×64 | sign of a football shop |
| `7.12` | 160, 64 | 96×64 | billboard of a game about a police robot, lying on its side |
| `7.13` | 64, 192 | 64×64 | violet brick |
| `10.0` | 0, 0 | 256×256 | twenty shop fronts |
| `11.0` | 0, 0 | 256×256 | blue sky with clouds; white hotels |
| `12.0` | 0, 0 | 256×64 | beach hotels |
| `12.1` | 0, 64 | 256×128 | sea with surf and beach |
| `12.2` | 0, 192 | 256×64 | blue haze |

### `BL1` Stoney Creek

Pages `CW/LOCBL/BL1.TRK`: 1421 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `fdb053e5abc317e8` | 13 |
| 2 | `758e787ca4b1c2de` | 1 |
| 3 | `16df9af017a19e5b` | 3 |
| 4 | `684d58454b8b6231` | 5 |
| 5 | `a4fc7155eb1207fb` | 8 |
| 6 | `cfd255df1cab6a77` | 8 |
| 7 | `d1d55783e0fb3210` | 8 |
| 9 | `e5de608fba8d3728` | 28 |
| 10 | `ed41fae84ad6e57d` | 1 |
| 11 | `38a835575e8d7610` | 1 |
| 12 | `5cb2498306d205d6` | 2 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 128, 0 | 128×8 | black |
| `1.1` | 0, 40 | 256×80 | road with sand drifting in |
| `1.2` | 128, 224 | 64×32 | steel guard rail |
| `1.3` | 0, 120 | 256×64 | edge from rock to road |
| `1.4` | 0, 8 | 256×16 | chequered line |
| `1.5` | 192, 192 | 64×64 | wooden cross frame |
| `1.6` | 0, 184 | 256×8 | dark edge |
| `1.7` | 0, 192 | 96×64 | six yellow signs for bends |
| `1.8` | 96, 224 | 32×32 | end of a sign |
| `1.9` | 96, 192 | 32×32 | speed limit sign |
| `1.10` | 0, 24 | 256×16 | road |
| `1.11` | 0, 0 | 128×8 | black |
| `1.12` | 128, 192 | 64×32 | orange closed road sign |
| `2.0` | 0, 0 | 256×256 | brown rock face |
| `3.0` | 0, 0 | 64×128 | rock with a man's face in it |
| `3.1` | 64, 0 | 192×256 | rock with ledges |
| `3.2` | 0, 128 | 64×128 | rock with ledges |
| `4.0` | 0, 160 | 256×96 | road with sand drifting in |
| `4.1` | 0, 128 | 256×32 | edge from sand to road |
| `4.2` | 192, 0 | 64×64 | light blue |
| `4.3` | 192, 64 | 64×64 | tunnel wall with lamps |
| `4.4` | 0, 0 | 192×128 | tunnel wall with niches and a grating |
| `5.0` | 64, 64 | 64×64 | steel tube |
| `5.1` | 128, 192 | 64×64 | yellow loading sign and an empty frame |
| `5.2` | 64, 0 | 64×64 | two green road signs |
| `5.3` | 128, 0 | 128×128 | grey rock, red boards and two bushes |
| `5.4` | 64, 192 | 64×64 | wooden cross frame |
| `5.5` | 0, 0 | 64×256 | two fir trees |
| `5.6` | 64, 128 | 128×64 | sign of a mining company |
| `5.7` | 192, 128 | 64×128 | steel lattice, open and over sand |
| `6.0` | 128, 64 | 64×64 | red stone wall |
| `6.1` | 0, 64 | 128×64 | stone house with a door and a small window |
| `6.2` | 0, 0 | 192×64 | stone house with an arched window |
| `6.3` | 192, 0 | 64×64 | window with diamond panes and shutters |
| `6.4` | 0, 192 | 64×64 | wooden rail over a stone edge |
| `6.5` | 64, 192 | 192×64 | pale stone house with a door |
| `6.6` | 0, 128 | 192×64 | grey stone house with a door and a lantern |
| `6.7` | 192, 64 | 64×128 | two barred windows |
| `7.0` | 96, 128 | 64×64 | chequer plate |
| `7.1` | 160, 128 | 96×64 | green container |
| `7.2` | 160, 192 | 96×64 | orange container with white stripes |
| `7.3` | 0, 0 | 192×128 | rock behind wooden beams, with a lamp |
| `7.4` | 0, 128 | 96×64 | round lamps and dark brick |
| `7.5` | 192, 0 | 64×128 | steel girder |
| `7.6` | 0, 192 | 64×64 | pipes |
| `7.7` | 64, 192 | 96×64 | brown container with black stripes |
| `10.0` | 0, 0 | 256×256 | billboards: a fish restaurant, a cinema, the web site of the maker, chicken, a game about a police robot; a hotel sign; two fields marked as not used; crate |
| `11.0` | 0, 0 | 256×256 | sky with clouds over sand hills |
| `12.0` | 0, 128 | 256×128 | rocks with a deep gap |
| `12.1` | 0, 0 | 256×128 | row of rocks over sand |

### `BL2` High Noon

Pages `CW/LOCBL/BL2.TRK`: 2033 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `d445146b96eb8f72` | 2 |
| 2 | `1f7e29ef9d1743a3` | 5 |
| 3 | `6f9caf18f6b332a6` | 8 |
| 4 | `e8ce8225804eb678` | 5 |
| 5 | `a432ef52f1601434` | 3 |
| 6 | `528c564f2db98caf` | 13 |
| 7 | `45ab96c27d2e9644` | 8 |
| 9 | `752b024e697e1848` | 28 |
| 10 | `e7dcfeed0c051e67` | 1 |
| 11 | `befeee2e291a2dab` | 1 |
| 12 | `d9b7cafa6fee1412` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 0, 128 | 256×128 | ruined adobe wall with a barred door and a window |
| `1.1` | 0, 0 | 256×128 | old wooden saloon with three windows |
| `2.0` | 128, 128 | 128×64 | adobe wall with two holes |
| `2.1` | 128, 192 | 64×64 | barred window in adobe |
| `2.2` | 192, 192 | 64×64 | reed roof |
| `2.3` | 128, 0 | 128×128 | adobe wall with a barred door |
| `2.4` | 0, 0 | 128×256 | brick house with a steel door |
| `3.0` | 128, 64 | 128×32 | stone with the name of the cemetery |
| `3.1` | 176, 0 | 20×64 | slim statue |
| `3.2` | 192, 128 | 64×128 | brown earth |
| `3.3` | 0, 0 | 128×96 | tiled roof |
| `3.4` | 196, 0 | 60×64 | weathered statues |
| `3.5` | 0, 96 | 192×160 | ruined wooden house |
| `3.6` | 128, 0 | 48×64 | statue of an angel |
| `3.7` | 192, 96 | 64×32 | old tiles in two colours |
| `4.0` | 64, 0 | 64×64 | dark gravestone |
| `4.1` | 64, 64 | 64×64 | gravestone in yellow grass |
| `4.2` | 0, 0 | 64×128 | tomb with a cross |
| `4.3` | 0, 128 | 256×128 | brown rock |
| `4.4` | 128, 0 | 128×128 | pale ruin with two arched windows |
| `5.0` | 0, 0 | 128×128 | dry yellow grass |
| `5.1` | 128, 0 | 128×128 | stones in yellow grass |
| `5.2` | 0, 128 | 256×128 | dry stone wall with plants |
| `6.0` | 64, 192 | 128×64 | edge from yellow grass to sand |
| `6.1` | 0, 0 | 64×96 | cactus |
| `6.2` | 128, 128 | 64×64 | edge from earth to sand |
| `6.3` | 64, 128 | 64×64 | sand with stones |
| `6.4` | 0, 128 | 64×64 | dark earth |
| `6.5` | 64, 0 | 64×96 | dead tree |
| `6.6` | 128, 64 | 64×64 | yellow chevrons over a pebble wall |
| `6.7` | 128, 0 | 128×64 | sand and gravel |
| `6.8` | 64, 96 | 64×32 | dark green |
| `6.9` | 0, 96 | 64×32 | boards |
| `6.10` | 192, 64 | 32×192 | sand |
| `6.11` | 0, 192 | 64×64 | edge from dark earth to sand |
| `6.12` | 224, 64 | 32×192 | sand |
| `7.0` | 192, 192 | 64×64 | olive |
| `7.1` | 128, 0 | 64×64 | wooden rail over brick |
| `7.2` | 0, 0 | 64×64 | white brick wall |
| `7.3` | 192, 64 | 64×64 | yellow chevrons over white brick |
| `7.4` | 192, 128 | 64×64 | dry branches |
| `7.5` | 64, 0 | 64×64 | wooden rail over a pebble wall |
| `7.6` | 192, 0 | 64×64 | brown earth |
| `7.7` | 0, 64 | 192×192 | old wooden shop with three windows |
| `10.0` | 0, 0 | 256×256 | red cliff faces, with yellow plants |
| `11.0` | 0, 0 | 256×256 | mountains under clouds, two strips |
| `12.0` | 0, 0 | 256×256 | misty dry wood under a grey sky |

### `BL3` Kirk Rock

Pages `CW/LOCBL/BL3.TRK`: 1467 texture records, 8 of them move (in `5.2`).

| Page | Pack name | Regions |
|---|---|---|
| 1 | `4b217659441099ac` | 5 |
| 2 | `0682e36b6f3a2340` | 1 |
| 3 | `069412b65db2139e` | 1 |
| 4 | `584381f0eda6b0b0` | 9 |
| 5 | `75914b1d02c01c0e` | 6 |
| 6 | `aa1b92ea2f20eab7` | 7 |
| 7 | `a12801c372e51159` | 1 |
| 9 | `c4c747cbe73aedc6` | 28 |
| 10 | `4acf7f2101a708ad` | 1 |
| 11 | `0cba34ad1f20648b` | 1 |
| 12 | `50a6046435468cf5` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 0, 248 | 256×8 | black |
| `1.1` | 0, 0 | 256×8 | black |
| `1.2` | 0, 24 | 256×96 | road with sand drifting in |
| `1.3` | 0, 8 | 256×16 | chequered line |
| `1.4` | 0, 120 | 256×128 | edge from rock to road, and black |
| `2.0` | 0, 0 | 256×256 | brown rock face |
| `3.0` | 0, 0 | 256×256 | rock with ledges |
| `4.0` | 192, 160 | 32×32 | empty |
| `4.1` | 224, 144 | 16×48 | empty |
| `4.2` | 240, 128 | 16×64 | empty |
| `4.3` | 0, 0 | 256×64 | empty |
| `4.4` | 0, 128 | 192×128 | wall of an old pueblo with holes |
| `4.5` | 192, 128 | 48×16 | front of a machine |
| `4.6` | 192, 144 | 32×16 | piece of wood |
| `4.7` | 0, 64 | 256×64 | tunnel wall with a grating and lamps |
| `4.8` | 192, 192 | 64×64 | concrete panel |
| `5.0` | 128, 128 | 128×64 | empty |
| `5.1` | 128, 0 | 128×128 | two bushes |
| `5.2` | 64, 0 | 64×256 | white water |
| `5.3` | 0, 0 | 64×256 | two fir trees |
| `5.4` | 192, 192 | 64×64 | dark slats |
| `5.5` | 128, 192 | 64×64 | empty |
| `6.0` | 128, 96 | 64×32 | empty |
| `6.1` | 64, 64 | 128×32 | empty |
| `6.2` | 192, 0 | 64×128 | empty |
| `6.3` | 0, 96 | 128×160 | track between rocks, with a wooden bridge |
| `6.4` | 0, 64 | 64×32 | steel guard rail |
| `6.5` | 128, 128 | 128×128 | rock in the shape of a skull |
| `6.6` | 0, 0 | 192×64 | sand |
| `7.0` | 0, 0 | 256×256 | layered rock in four strips, one with words scratched in it |
| `10.0` | 0, 0 | 256×256 | red rock with plants, from above |
| `11.0` | 0, 0 | 256×256 | layered cliff |
| `12.0` | 0, 0 | 256×256 | layered rock in four strips, some with caves, against the sky |

### `MG1` Rajin Cajun

Pages `CW/LOCMG/MG1.TRK`: 1283 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `3ac276e474ba6f42` | 8 |
| 2 | `a5186bce6ac6b700` | 9 |
| 3 | `293418745a482b0a` | 18 |
| 4 | `9d9159998bb1f582` | 11 |
| 5 | `adec91f1a7c77a16` | 15 |
| 6 | `40e2c680105e6046` | 10 |
| 7 | `fc74651f5294ed8f` | 3 |
| 9 | `1648dcce3b9aa81c` | 28 |
| 10 | `55238cdd1e2fa461` | 1 |
| 11 | `75b5978107c42cc2` | 1 |
| 12 | `2104e332bfdda594` | 4 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 64, 192 | 64×32 | dark water or asphalt, and black |
| `1.1` | 0, 128 | 64×96 | dark water or asphalt, and black |
| `1.2` | 0, 0 | 168×64 | concrete pavement with kerb |
| `1.3` | 64, 128 | 192×64 | crazy paving and earth |
| `1.4` | 128, 192 | 128×64 | kerb of stone blocks |
| `1.5` | 0, 224 | 128×32 | dark brick |
| `1.6` | 168, 0 | 88×128 | grass with an earth path |
| `1.7` | 0, 64 | 168×64 | lawns between paths |
| `2.0` | 32, 128 | 32×128 | filler |
| `2.1` | 0, 64 | 128×64 | mossy old wall |
| `2.2` | 192, 128 | 64×128 | house with stone window frames |
| `2.3` | 192, 64 | 64×64 | right half of a pale tree |
| `2.4` | 0, 128 | 32×128 | palm tree |
| `2.5` | 0, 0 | 256×64 | row of leafy trees and the top of the pale tree |
| `2.6` | 128, 128 | 64×128 | violet house with a shop window |
| `2.7` | 64, 128 | 64×128 | grey house with a tall window |
| `2.8` | 128, 64 | 64×64 | billboard of a game about a police robot |
| `3.0` | 128, 96 | 64×32 | beam, and filler |
| `3.1` | 32, 32 | 32×64 | filler |
| `3.2` | 192, 24 | 8×8 | filler |
| `3.3` | 232, 128 | 24×128 | sign of the aquarium, lying on its side |
| `3.4` | 0, 128 | 64×128 | painting of a jazz player over a shop window |
| `3.5` | 128, 0 | 32×32 | orange and white awning |
| `3.6` | 192, 96 | 64×32 | two fans |
| `3.7` | 0, 96 | 64×32 | bush |
| `3.8` | 64, 64 | 64×64 | two iron balustrades |
| `3.9` | 160, 0 | 32×32 | green |
| `3.10` | 128, 32 | 72×64 | concrete |
| `3.11` | 200, 0 | 56×96 | blue doors |
| `3.12` | 32, 0 | 32×32 | blue and white awning |
| `3.13` | 192, 0 | 8×24 | black and yellow stripes |
| `3.14` | 0, 0 | 32×96 | filler |
| `3.15` | 64, 128 | 64×128 | violet roof over a red café |
| `3.16` | 64, 0 | 64×64 | iron balcony |
| `3.17` | 128, 128 | 104×128 | sign for live music over a green restaurant |
| `4.0` | 128, 128 | 64×64 | corrugated metal, grey and rusty |
| `4.1` | 0, 64 | 192×64 | long boarded wall with a door and a window |
| `4.2` | 64, 192 | 128×64 | boards |
| `4.3` | 192, 0 | 64×80 | dark house with shop windows |
| `4.4` | 64, 0 | 64×64 | front with a shutter |
| `4.5` | 128, 0 | 64×64 | pale front with a dark window |
| `4.6` | 0, 128 | 64×64 | pale front with a sign for loading |
| `4.7` | 64, 128 | 64×64 | dirty wooden fronts |
| `4.8` | 0, 192 | 64×64 | dirty wooden fronts |
| `4.9` | 192, 80 | 64×176 | brick, and the sign of a warehouse, lying on its side |
| `4.10` | 0, 0 | 64×64 | brown slats |
| `5.0` | 232, 104 | 24×152 | filler |
| `5.1` | 128, 104 | 40×64 | filler |
| `5.2` | 128, 96 | 64×8 | filler |
| `5.3` | 224, 64 | 32×40 | filler |
| `5.4` | 192, 48 | 32×56 | filler |
| `5.5` | 0, 96 | 128×160 | two pale houses with arched doors |
| `5.6` | 168, 104 | 64×152 | ochre house with arched windows |
| `5.7` | 128, 168 | 40×88 | ochre doorway |
| `5.8` | 0, 0 | 32×32 | pale stone |
| `5.9` | 128, 0 | 96×48 | stone cornice |
| `5.10` | 128, 48 | 64×48 | iron sign of the old quarter |
| `5.11` | 32, 32 | 96×64 | iron balustrade with a post |
| `5.12` | 32, 0 | 96×32 | rough stone |
| `5.13` | 224, 0 | 32×64 | filler |
| `5.14` | 0, 32 | 32×64 | blue steel tube |
| `6.0` | 224, 64 | 32×192 | filler |
| `6.1` | 0, 64 | 64×32 | filler |
| `6.2` | 0, 0 | 64×64 | filler |
| `6.3` | 0, 200 | 64×56 | filler |
| `6.4` | 64, 0 | 192×64 | concrete, road edge and yellow chevrons |
| `6.5` | 0, 168 | 64×32 | glass and iron scrolls |
| `6.6` | 0, 96 | 128×72 | brick house with two windows |
| `6.7` | 64, 168 | 64×88 | brick house with an arched door |
| `6.8` | 128, 64 | 96×192 | ochre house with a balcony on columns |
| `6.9` | 64, 64 | 64×32 | boarded fence |
| `7.0` | 0, 0 | 256×192 | road: patches, lines, grass edges, chequered line |
| `7.1` | 0, 192 | 96×64 | blue railing |
| `7.2` | 96, 192 | 160×64 | pieces of a carnival figure: glove, boot and mask |
| `10.0` | 0, 0 | 256×256 | garlands and masks of the carnival; three houses, one with a café |
| `11.0` | 0, 0 | 256×256 | orange and violet clouds |
| `12.0` | 0, 192 | 256×64 | filler |
| `12.1` | 0, 0 | 256×64 | dark green |
| `12.2` | 0, 128 | 256×64 | white paddle steamer |
| `12.3` | 0, 64 | 256×64 | white river boat |

### `MG2` Big Easy

Pages `CW/LOCMG/MG2.TRK`: 752 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `33d65c08bc862eee` | 8 |
| 2 | `6fda90aa2c6c9d5b` | 7 |
| 3 | `ba53519e22dba1a1` | 18 |
| 4 | `39988dc9dd7938b4` | 7 |
| 5 | `761ea547319abffc` | 15 |
| 6 | `801b2c40e24f67a1` | 7 |
| 7 | `27d8f74f91672df4` | 8 |
| 9 | `8b6522f3102da0a7` | 30 |
| 10 | `4ca2f2d078887dcf` | 1 |
| 11 | `870ea9e47e9dbba9` | 1 |
| 12 | `f74adfd40be40f61` | 3 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 0, 192 | 128×32 | blue water |
| `1.1` | 182, 36 | 26×28 | filler |
| `1.2` | 0, 224 | 128×32 | dark brick |
| `1.3` | 0, 64 | 256×128 | asphalt, grass, crazy paving and earth |
| `1.4` | 128, 192 | 128×64 | kerb of stone blocks |
| `1.5` | 0, 36 | 182×28 | red cupboards |
| `1.6` | 208, 0 | 48×64 | red bookcase |
| `1.7` | 0, 0 | 208×36 | cupboards of a kitchen and blue tiles |
| `2.0` | 160, 208 | 48×48 | filler |
| `2.1` | 160, 160 | 64×48 | filler |
| `2.2` | 224, 128 | 32×80 | filler |
| `2.3` | 208, 208 | 48×48 | grass |
| `2.4` | 0, 160 | 160×96 | palm trunk and the lower part of a pale tree |
| `2.5` | 0, 128 | 224×32 | palm top, top of the pale tree and a bush |
| `2.6` | 0, 0 | 256×128 | row of trees, tangled branches, right half of a pale tree |
| `3.0` | 0, 224 | 32×32 | filler |
| `3.1` | 224, 192 | 32×64 | filler |
| `3.2` | 192, 32 | 32×32 | filler |
| `3.3` | 64, 32 | 64×96 | black |
| `3.4` | 160, 192 | 64×64 | filler |
| `3.5` | 160, 32 | 32×32 | picture frame |
| `3.6` | 0, 0 | 64×128 | edge from road to grass |
| `3.7` | 32, 224 | 128×32 | dirty wooden fronts |
| `3.8` | 0, 192 | 160×32 | wooden frame, and filler |
| `3.9` | 192, 128 | 64×64 | dirty wooden fronts |
| `3.10` | 128, 0 | 32×64 | filler |
| `3.11` | 224, 0 | 32×64 | filler |
| `3.12` | 0, 128 | 192×64 | boarded house with a door and a window |
| `3.13` | 192, 64 | 64×64 | parquet |
| `3.14` | 128, 64 | 64×64 | blue carpet with a border |
| `3.15` | 160, 0 | 32×32 | wooden door panel |
| `3.16` | 64, 0 | 64×32 | cracked concrete |
| `3.17` | 192, 0 | 32×32 | pale plaster |
| `4.0` | 192, 72 | 64×56 | empty |
| `4.1` | 128, 0 | 128×32 | empty |
| `4.2` | 0, 128 | 256×128 | dense wood with pale trunks |
| `4.3` | 0, 64 | 192×64 | brown boarded wall with a door and a window |
| `4.4` | 192, 32 | 64×40 | stone edge with plants |
| `4.5` | 128, 32 | 64×32 | white ornamental fence |
| `4.6` | 0, 0 | 128×64 | trees behind a white picket fence |
| `5.0` | 224, 64 | 32×88 | filler |
| `5.1` | 8, 64 | 40×32 | filler |
| `5.2` | 192, 48 | 32×104 | filler |
| `5.3` | 0, 96 | 128×160 | two pale houses with arched doors |
| `5.4` | 128, 64 | 64×192 | pale house with pointed windows |
| `5.5` | 32, 32 | 32×32 | pale stone |
| `5.6` | 0, 0 | 32×64 | pale stone |
| `5.7` | 32, 0 | 192×32 | rough stone and a stone cornice |
| `5.8` | 128, 32 | 96×16 | the lower part of the cornice |
| `5.9` | 192, 152 | 64×104 | iron balcony in two forms |
| `5.10` | 48, 64 | 16×32 | dark wood |
| `5.11` | 0, 64 | 8×32 | filler |
| `5.12` | 64, 32 | 64×64 | blue iron balustrade with a post |
| `5.13` | 224, 0 | 32×64 | wooden lattice |
| `5.14` | 128, 48 | 64×16 | filler |
| `6.0` | 224, 64 | 32×192 | filler |
| `6.1` | 0, 64 | 64×32 | filler |
| `6.2` | 0, 0 | 64×64 | light boards |
| `6.3` | 64, 0 | 192×64 | concrete with stains |
| `6.4` | 128, 64 | 96×192 | ochre house with a balcony on columns |
| `6.5` | 0, 96 | 128×160 | brick house with windows and an arched door |
| `6.6` | 64, 64 | 64×32 | boarded fence |
| `7.0` | 0, 128 | 64×64 | filler |
| `7.1` | 64, 0 | 192×16 | black |
| `7.2` | 64, 128 | 192×64 | wooden wall with hanging plants |
| `7.3` | 64, 16 | 192×112 | road: lines, grass edges, chequered line |
| `7.4` | 0, 0 | 64×128 | grass edge |
| `7.5` | 192, 192 | 64×64 | pebbles |
| `7.6` | 0, 192 | 96×64 | blue railing |
| `7.7` | 96, 192 | 96×64 | stone wall with hanging plants |
| `10.0` | 0, 0 | 256×256 | room with striped wallpaper and a portrait; three large houses; billboard of a basketball game; sign of a plantation |
| `11.0` | 0, 0 | 256×256 | palm wood; river front with white houses; harbour with two boats |
| `12.0` | 0, 192 | 256×64 | filler |
| `12.1` | 0, 64 | 256×128 | outlines of two boats, blank |
| `12.2` | 0, 0 | 256×64 | cloudy sky |

### `MG3` Swamp Romp

Pages `CW/LOCMG/MG3.TRK`: 1422 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `5170991e71858781` | 9 |
| 2 | `a9d1f21b731012fd` | 10 |
| 3 | `fbda0071ca9377b4` | 17 |
| 4 | `de574f564682693c` | 11 |
| 5 | `bc52658202fdfc37` | 14 |
| 6 | `f1f91e3347ee273e` | 9 |
| 7 | `141565ba19d47c5f` | 11 |
| 9 | `ace2369c51697822` | 28 |
| 10 | `1499a19f6488fadd` | 1 |
| 11 | `1fd90fac2607721d` | 1 |
| 12 | `5bcc5fdf52ff3e4a` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 0, 0 | 168×64 | pavement by night with kerb |
| `1.1` | 64, 128 | 64×64 | crazy paving by night |
| `1.2` | 0, 224 | 256×32 | dark brick, with hanging plants |
| `1.3` | 0, 208 | 256×16 | edge from path to grass |
| `1.4` | 128, 128 | 128×64 | dark rock |
| `1.5` | 168, 0 | 88×128 | dark green grass, path and a chequered line |
| `1.6` | 0, 64 | 168×64 | path with a chequered line |
| `1.7` | 0, 128 | 64×64 | rock with a torch |
| `1.8` | 0, 192 | 256×16 | dry earth |
| `2.0` | 232, 0 | 24×64 | filler |
| `2.1` | 0, 64 | 128×64 | mossy wall by night |
| `2.2` | 192, 128 | 64×128 | house with stone window frames |
| `2.3` | 128, 64 | 64×64 | tomb with two arches |
| `2.4` | 0, 0 | 192×64 | row of trees by night |
| `2.5` | 128, 128 | 64×128 | house with a shop window |
| `2.6` | 64, 128 | 64×128 | house with a tall window |
| `2.7` | 0, 128 | 64×128 | dark rock |
| `2.8` | 192, 0 | 40×64 | pointed stone arch |
| `2.9` | 192, 64 | 64×64 | tomb with two pointed windows |
| `3.0` | 224, 224 | 32×32 | filler |
| `3.1` | 240, 64 | 16×96 | filler |
| `3.2` | 0, 0 | 32×32 | filler |
| `3.3` | 64, 184 | 64×72 | yellow sign that warns of alligators |
| `3.4` | 160, 0 | 96×40 | burning house: boards and windows |
| `3.5` | 0, 128 | 64×128 | painting of a jazz player over a shop window |
| `3.6` | 128, 0 | 32×32 | turquoise and white awning |
| `3.7` | 128, 64 | 112×96 | iron balcony over a cornice |
| `3.8` | 128, 224 | 96×32 | stone with a wreath |
| `3.9` | 128, 160 | 128×64 | tomb wall with an angel and a cross |
| `3.10` | 0, 32 | 64×32 | concrete |
| `3.11` | 64, 64 | 64×120 | gravestone in grass |
| `3.12` | 32, 0 | 32×32 | red and white awning |
| `3.13` | 128, 32 | 32×32 | fireplace |
| `3.14` | 160, 40 | 96×24 | old boards |
| `3.15` | 64, 0 | 64×64 | iron balcony |
| `3.16` | 0, 64 | 64×64 | stone arch |
| `4.0` | 128, 128 | 64×64 | corrugated metal by night |
| `4.1` | 0, 64 | 192×64 | long boarded wall with a door and a window |
| `4.2` | 64, 192 | 128×64 | boards |
| `4.3` | 192, 0 | 64×80 | dark house with shop windows |
| `4.4` | 64, 0 | 64×64 | front with a shutter |
| `4.5` | 128, 0 | 64×64 | front with a dark window |
| `4.6` | 0, 128 | 64×64 | front with a sign for loading |
| `4.7` | 64, 128 | 64×64 | dirty wooden fronts |
| `4.8` | 0, 192 | 64×64 | dirty wooden fronts |
| `4.9` | 192, 80 | 64×176 | brick, and the sign of a warehouse, lying on its side |
| `4.10` | 0, 0 | 64×64 | slats |
| `5.0` | 160, 200 | 32×56 | filler |
| `5.1` | 192, 112 | 64×144 | filler |
| `5.2` | 224, 0 | 32×48 | filler |
| `5.3` | 0, 96 | 128×160 | two pale houses by night |
| `5.4` | 128, 200 | 32×56 | oar or paddle, black |
| `5.5` | 0, 0 | 32×32 | pale stone |
| `5.6` | 128, 0 | 96×48 | stone cornice |
| `5.7` | 128, 48 | 64×48 | iron sign of the old quarter |
| `5.8` | 32, 32 | 96×64 | iron balustrade with a post |
| `5.9` | 32, 0 | 96×32 | rough stone |
| `5.10` | 128, 96 | 64×40 | yellow chevrons |
| `5.11` | 192, 48 | 64×64 | billboard of an alligator farm |
| `5.12` | 128, 136 | 64×64 | rock with a carved mask |
| `5.13` | 0, 32 | 32×64 | brown steel tube |
| `6.0` | 136, 192 | 24×64 | filler |
| `6.1` | 0, 64 | 32×32 | filler |
| `6.2` | 0, 192 | 136×64 | filler |
| `6.3` | 32, 64 | 32×64 | black |
| `6.4` | 0, 96 | 32×32 | swamp water, with a shore |
| `6.5` | 64, 0 | 192×128 | dark bushes over grass |
| `6.6` | 0, 128 | 160×64 | grass and crazy paving |
| `6.7` | 0, 0 | 64×64 | dark rock |
| `6.8` | 160, 128 | 96×128 | two hanging branches |
| `7.0` | 224, 224 | 8×32 | empty |
| `7.1` | 160, 216 | 72×8 | empty |
| `7.2` | 232, 176 | 24×80 | empty |
| `7.3` | 0, 176 | 96×16 | empty |
| `7.4` | 96, 224 | 64×32 | fire over dark boards |
| `7.5` | 160, 176 | 72×40 | back of an alligator |
| `7.6` | 96, 176 | 64×48 | iron scrolls |
| `7.7` | 0, 0 | 256×176 | road by night: patches, lines, grass edges |
| `7.8` | 0, 192 | 96×64 | railing by night |
| `7.9` | 160, 224 | 32×32 | pale roots |
| `7.10` | 192, 224 | 32×32 | white bird in the dark |
| `10.0` | 0, 0 | 256×256 | wood by night, twice |
| `11.0` | 0, 0 | 256×256 | night sky with stars |
| `12.0` | 0, 0 | 256×256 | dark green, and filler in the outlines of two boats |

### `JT1` Velodrome

Pages `CW/LOCJT/JT1.TRK`: 85 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `109ea2f3225df76e` | 14 |
| 2 | `af0180b454722bc5` | 8 |
| 3 | `d1dd32f4eace606f` | 7 |
| 4 | `8367ddfdcbfbbe62` | 4 |
| 5 | `45cbcd906246837e` | 5 |
| 6 | `80cd5c30dd34cbdb` | 13 |
| 7 | `e9f9534d19b649d6` | 4 |
| 9 | `a24dd85e3fe13609` | 28 |
| 10 | `ee2e2dc5a3f4dbc4` | 1 |
| 11 | `1f6c192c220b1c4d` | 1 |
| 12 | `7dcfe55376cfea0c` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 160, 96 | 96×160 | steel pipe with an elbow and a white lamp |
| `1.1` | 32, 160 | 128×32 | framed banner that welcomes racing fans |
| `1.2` | 128, 96 | 32×32 | empty |
| `1.3` | 128, 64 | 64×32 | empty |
| `1.4` | 64, 64 | 64×64 | blue signal lamp and a small ladder |
| `1.5` | 64, 32 | 128×32 | empty |
| `1.6` | 64, 0 | 192×32 | empty |
| `1.7` | 0, 0 | 64×64 | lit white panel |
| `1.8` | 0, 192 | 32×64 | empty |
| `1.9` | 0, 64 | 64×64 | empty |
| `1.10` | 32, 192 | 128×64 | crowd |
| `1.11` | 192, 32 | 64×64 | glowing lava |
| `1.12` | 0, 128 | 160×32 | empty |
| `1.13` | 0, 160 | 32×32 | end of a pipe |
| `2.0` | 128, 128 | 64×64 | blue window in a dark frame |
| `2.1` | 192, 128 | 64×64 | dark concrete |
| `2.2` | 128, 192 | 64×64 | roller door |
| `2.3` | 128, 96 | 128×32 | three round openings |
| `2.4` | 0, 32 | 128×224 | two posts |
| `2.5` | 0, 0 | 256×32 | three round openings, and a dark wall with a skull in it |
| `2.6` | 128, 32 | 128×64 | blue light |
| `2.7` | 192, 192 | 64×64 | three colours: orange, white, red |
| `3.0` | 0, 64 | 256×128 | machine hall: concrete, pipes, girder |
| `3.1` | 128, 192 | 64×64 | steel posts |
| `3.2` | 64, 192 | 64×64 | chequer plate with a yellow and black edge |
| `3.3` | 0, 192 | 64×64 | chequer plate |
| `3.4` | 192, 192 | 64×64 | concrete with a yellow and black edge |
| `3.5` | 64, 0 | 192×64 | empty |
| `3.6` | 0, 0 | 64×64 | empty |
| `4.0` | 0, 64 | 256×64 | thick dark pipe |
| `4.1` | 0, 128 | 256×128 | empty |
| `4.2` | 0, 0 | 192×64 | tunnel wall with a niche |
| `4.3` | 192, 0 | 64×64 | red |
| `5.0` | 128, 32 | 64×32 | pipe frame |
| `5.1` | 192, 0 | 64×256 | dark wall with a blue window |
| `5.2` | 128, 64 | 64×192 | dark wall with a wide blue window |
| `5.3` | 0, 0 | 128×256 | empty |
| `5.4` | 128, 0 | 64×32 | yellow sign of a closed railway |
| `6.0` | 0, 56 | 256×8 | dark edge |
| `6.1` | 128, 0 | 128×24 | dark edge |
| `6.2` | 0, 40 | 256×16 | chequered line |
| `6.3` | 128, 192 | 64×64 | steel guard rail |
| `6.4` | 128, 128 | 64×64 | wooden crate |
| `6.5` | 96, 224 | 32×32 | end of a sign |
| `6.6` | 0, 192 | 96×64 | six yellow signs for bends |
| `6.7` | 128, 24 | 128×16 | road with a yellow line |
| `6.8` | 0, 0 | 128×40 | road with a yellow line |
| `6.9` | 0, 64 | 256×64 | round lamps, dark brick and concrete |
| `6.10` | 192, 128 | 64×128 | concrete with a yellow and black edge |
| `6.11` | 0, 128 | 128×64 | barred window, round lamp and concrete |
| `6.12` | 96, 192 | 32×32 | speed limit sign |
| `7.0` | 0, 127 | 1×66 | light edge |
| `7.1` | 1, 127 | 255×129 | machine hall: pipes, posts, a door |
| `7.2` | 0, 193 | 1×63 | machine hall: pipes, posts, a door |
| `7.3` | 0, 0 | 256×127 | machine hall: lamps, pipes, girder |
| `10.0` | 0, 0 | 256×256 | four framed billboards: a basketball game, a game about a police robot, the studio, a game with toy cars |
| `11.0` | 0, 0 | 256×256 | red sky over black fir trees |
| `12.0` | 0, 0 | 256×256 | rocks over sand, the rest is empty |

### `JT2` Road to Ruin

Pages `CW/LOCJT/JT2.TRK`: 617 texture records, 2 of them move (in `5.3`).

| Page | Pack name | Regions |
|---|---|---|
| 1 | `dd049fd54a25aa52` | 3 |
| 2 | `e709228224078126` | 4 |
| 3 | `f3d8f99a0192633c` | 5 |
| 4 | `d992c914040d981c` | 3 |
| 5 | `a7a5d9b704df4a83` | 9 |
| 6 | `3e16f7f9a5de7c90` | 7 |
| 7 | `3adebc5f66d64436` | 7 |
| 9 | `08803a343a26811e` | 28 |
| 10 | `5c19f5edf11e905e` | 1 |
| 11 | `20e6f51509f23d56` | 1 |
| 12 | `31da00ecd6cbfc68` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 128, 128 | 128×128 | dark wood with pale trunks |
| `1.1` | 0, 0 | 256×128 | ruined road with cracks and grass |
| `1.2` | 0, 128 | 128×128 | dark wood with pale trunks |
| `2.0` | 0, 0 | 256×128 | edge from earth to grass |
| `2.1` | 0, 128 | 256×64 | temple wall with a break in it |
| `2.2` | 0, 192 | 192×64 | temple wall, and blank |
| `2.3` | 192, 192 | 64×64 | crossed planks |
| `3.0` | 128, 0 | 128×192 | grass and dry grass between stone borders |
| `3.1` | 0, 128 | 128×128 | dark green |
| `3.2` | 128, 192 | 64×64 | dark green |
| `3.3` | 0, 0 | 128×128 | grass and dry grass |
| `3.4` | 192, 192 | 64×64 | dark green |
| `4.0` | 0, 128 | 192×128 | worn wall with the faded poster of a television heroine |
| `4.1` | 192, 0 | 64×256 | empty |
| `4.2` | 0, 0 | 192×128 | worn wall with the faded picture of a soldier |
| `5.0` | 0, 64 | 64×64 | dark boards |
| `5.1` | 128, 192 | 64×64 | dark green |
| `5.2` | 128, 160 | 64×32 | concrete barrier |
| `5.3` | 192, 0 | 64×256 | white water |
| `5.4` | 128, 128 | 64×32 | yellow chevrons |
| `5.5` | 0, 128 | 64×128 | old house front with a door |
| `5.6` | 128, 0 | 64×128 | yellow edge with holes |
| `5.7` | 64, 0 | 64×256 | dark trees, two pieces |
| `5.8` | 0, 0 | 64×64 | blank |
| `6.0` | 208, 192 | 48×64 | empty |
| `6.1` | 0, 64 | 192×64 | worn temple wall |
| `6.2` | 0, 0 | 256×64 | worn temple wall |
| `6.3` | 192, 64 | 64×64 | woven mat |
| `6.4` | 0, 128 | 128×128 | dark water |
| `6.5` | 128, 192 | 80×64 | stone head of a snake |
| `6.6` | 128, 128 | 128×64 | worn wall with red stains |
| `7.0` | 0, 0 | 192×64 | empty |
| `7.1` | 0, 192 | 64×64 | blue |
| `7.2` | 64, 192 | 192×64 | empty |
| `7.3` | 192, 0 | 64×128 | empty |
| `7.4` | 0, 64 | 128×128 | wall of skulls |
| `7.5` | 128, 128 | 128×64 | empty |
| `7.6` | 128, 64 | 64×64 | dark slats |
| `10.0` | 0, 0 | 256×256 | front of a temple with doors, in eleven pieces |
| `11.0` | 0, 0 | 256×256 | dull blue sky |
| `12.0` | 0, 0 | 256×256 | empty |

### `JT3` Circus Minimus

Pages `CW/LOCJT/JT3.TRK`: 112 texture records.

| Page | Pack name | Regions |
|---|---|---|
| 1 | `8f6955bf94ec2325` | 1 |
| 2 | `8f6955bf94ec2325` | 1 |
| 3 | `8f6955bf94ec2325` | 1 |
| 4 | `8f6955bf94ec2325` | 1 |
| 5 | `8f6955bf94ec2325` | 1 |
| 6 | `cda909b6e56f64df` | 5 |
| 7 | `8f6955bf94ec2325` | 1 |
| 9 | `6d944e4b56fc58a1` | 30 |
| 10 | `41b321ceb29579d5` | 1 |
| 11 | `10e68b54c8dba20f` | 1 |
| 12 | `8f6955bf94ec2325` | 1 |

| Texture | u, v | Size | What it is |
|---|---|---|---|
| `1.0` | 0, 0 | 256×256 | filler, the page is not used |
| `2.0` | 0, 0 | 256×256 | filler, the page is not used |
| `3.0` | 0, 0 | 256×256 | filler, the page is not used |
| `4.0` | 0, 0 | 256×256 | filler, the page is not used |
| `5.0` | 0, 0 | 256×256 | filler, the page is not used |
| `6.0` | 0, 0 | 128×128 | frame of two columns |
| `6.1` | 0, 128 | 96×128 | statue of a man with a racing tyre |
| `6.2` | 96, 128 | 48×128 | statue of a woman with a jug |
| `6.3` | 128, 0 | 128×128 | filler |
| `6.4` | 144, 128 | 112×128 | filler |
| `7.0` | 0, 0 | 256×256 | filler, the page is not used |
| `10.0` | 0, 0 | 256×256 | arena: seats, arches, reliefs, road with a chequered line, sand, water |
| `11.0` | 0, 0 | 256×256 | hills with ruins, three strips |
| `12.0` | 0, 0 | 256×256 | filler, the page is not used |

## Menus **[E]**

All in `CW/FEND/FE.TRK`.

### Pages 8 and 9 of the menus

Like the two of the tracks, of an earlier state: page 8 (pack name `d77119da79523e76`) has the
name plate of a Legend once more, larger, at 192, 0 (64×32); on page 9 (`2cf38b5deb58174e`) the
icons of the power-ups are others (a fist, a rocket, drops of oil) and the map is
the one of `BL3` in blue. The vehicles of the menus take their tyres from page 8.

### Backgrounds: `Bmdc`

320×256, two halves of 160×256 like a `.LSC`, sent to 320, 0 by `8008DFD0`.

| Id | What it is | Screens ([TEXTS.md](TEXTS.md#screens)) |
|---|---|---|
| 0 | dark engine, logo of the game, logo of the maker | 100, 200, 300, 400, 500, 600, 800 |
| 1 | chequered flag, title bar with arrows, names of the three classes | 1200, one player |
| 2 | the same twice, one above the other | 1200, two players |
| 3 | chequered flag, title bar with arrows | 1300 |
| 4 | chequered flag, no bar | 700, 1100, 1800 |
| 5 | tables for the five records of a track and its lap record | 1400 |
| 6 | chequered flag, no bar (the same picture as 4) | 1000 |
| 7 | heading of the Hall of Champs, title bar with arrows | 900 |
| 8 | chequered flag with a gold line | 1500 |
| 9 | gold chequered flag, heading of the ceremony | 1700 |
| 10 | table for the four best drivers of a cup, switch for the Legend, frame for a trophy | 1600, drivers |
| 11 | table for the four best teams of a cup, frame for a trophy | 1600, teams |

### Pieces: `Gmdc`

One part each, in the coding of a `.LSC` half (`u16` width, `u16` height, BS frame);
`8008E21C` decodes them to the place given by the screen. The sizes are multiples
of 16: what stands at the right and below the picture is padding.

| Id | Size | Sent to | Screen | What it is |
|---|---|---|---|---|
| 0 | 64×32 | 768, 256 | 1600 | switch between standard and Legend, Legend chosen |
| 1 | 128×80 | 768, 272 or 768, 336 | 700, 1100 | keyboard for names and passwords: letters, digits, space, back, end |
| 2 | 112×32 | 768, 256 | 1100 | box for the name of player 1: eight squares |
| 3 | 112×32 | 768, 288 | 1100 | the same for player 2 |
| 4 | 256×16 | 768, 256 or 768, 320 | 700, 1100 | gold line |
| 5 | 128×16 | 768, 256 | 500 | slider for a volume |
| 6 | 48×16 | 768, 320 | 1600 | head of a column of the table: driver |
| 7 | 192×112 | 768, 256 | 1300 | dark photograph of a car, behind the details of a track |
| 8 | 256×128 | 768, 256 | 1500 | table of a championship, six drivers: time, points |
| 9 | 256×128 | 768, 384 | 1500 | table of a championship, three teams |
| 10 | 112×32 | 896, 0 | 1500 | switch between the overall table and the race, table chosen |
| 11 | 112×32 | 896, 32 | 1500 | the same, race chosen |
| 12 | 16×32 | 768, 288 or 896, 64 | 1600, 1500 | two small arrows, up and down |

### Places: `Lmdc` and `Tmdc`

64×32, coded like `Gmdc`, sent to 512, 32 × n by `8008E13C` (screens 900 and
1300). `Lmdc` is a locale or a cup, `Tmdc` a track. **The id is not the number the
game uses**: it puts all 36 into one table in the order of the file, and takes
entry `4 × locale` for a locale and `4 × locale + track + 1` for a track.

| Entry | Id | What it is | Entry | Id | What it is |
|---|---|---|---|---|---|
| 0 | `Lmdc` 12 | road between rocks | 18 | `Tmdc` 22 | church of the western town |
| 1 | `Tmdc` 13 | waterfalls | 19 | `Tmdc` 23 | rock bridge |
| 2 | `Tmdc` 14 | mouth of a tunnel | 20 | `Lmdc` 16 | corner house at dusk |
| 3 | `Tmdc` 15 | high waterfall | 21 | `Tmdc` 17 | old street at dusk |
| 4 | `Lmdc` 0 | motorway by night before the city | 22 | `Tmdc` 18 | road to a large white house |
| 5 | `Tmdc` 1 | entrance of a car park | 23 | `Tmdc` 19 | swamp by night |
| 6 | `Tmdc` 2 | tunnel with a red and white post | 24 | `Lmdc` 24 | road with a word for the extra tracks |
| 7 | `Tmdc` 3 | containers at the water | 25 | `Tmdc` 25 | dark indoor bowl |
| 8 | `Lmdc` 4 | country road | 26 | `Tmdc` 26 | ruins of a temple |
| 9 | `Tmdc` 5 | red barn | 27 | `Tmdc` 27 | arena with a pool |
| 10 | `Tmdc` 6 | railway bridge | 28 | `Lmdc` 28 | three question marks |
| 11 | `Tmdc` 7 | bridge in the shape of an arch, with a pick-up | 29 | `Tmdc` 29 | question mark |
| 12 | `Lmdc` 8 | road in the dunes | 30 | `Tmdc` 30 | question mark |
| 13 | `Tmdc` 9 | road with trees and dunes | 31 | `Tmdc` 31 | question mark |
| 14 | `Tmdc` 10 | pink building with palms | 32 | `Lmdc` 32 | logo of the maker's sports games |
| 15 | `Tmdc` 11 | street of the beach town | 33 | `Tmdc` 33 | drawing of a track from above |
| 16 | `Lmdc` 20 | rock arch under the sun | 34 | `Tmdc` 34 | the same |
| 17 | `Tmdc` 21 | stone tunnel | 35 | `Tmdc` 35 | the same |

### Side views: `Crle`

Packed pictures with a palette of 64 colours each.

| Offset | Content |
|---|---|
| `+0`, `+2` | `u16` number of pictures, `u16` bits for a colour (6) |
| `+4` | 8 bytes, filled in by the game |
| `+12` | the palettes, 64 × `u16` each |
| then | 4 bytes a picture: `u16` start of its data in words, `u8` width − 1, `u8` height − 1 |
| then | the data: 32-bit words read from the highest bit. 4 bits say what follows: the low 3 + 1 = how many texels, the highest one 1 = all of one colour, 0 = each with its own. Every second line runs from right to left (`8009307C`) |

| Id | Pictures | Size | What they are |
|---|---|---|---|
| 0 | 171 | 64×20 | side view of each vehicle; the number is the group, `model × 3 + class` ([VEHICLES.md](VEHICLES.md)). Kept in free video memory (576, 0) between two uses |
| 1 | 5 | 128×80 | for the controller screen: analog controller, digital controller, neGcon, steering wheel, empty box for the calibration |

### Icon of the save: `McIc`

One, 416 bytes: a palette of 16 colours and three pictures of 16×16
([SAVES.md](SAVES.md)).

### Fonts: `Cfnt`

Loaded by `800441A4`; 16 shades, coloured by the palette. A record of 11 bytes a
character: code, width, height, u, v and the distances. In a race the fonts stand
from 448, 256 down, in the menus from 704, 256.

| File | Id | Characters | Picture | For |
|---|---|---|---|---|
| `FE.TRK` | 0 | 111: ASCII, and Ä Ö Ü ß à â ä ç è é ê ï ô ö ü | 256×27 | help texts and the line of buttons; the only one with accents **[H]** |
| `FE.TRK` | 1 | 69: letters, digits, some signs | 256×25 | rows of the menus, high and narrow **[H]** |
| `FE.TRK` | 2 | 53: letters | 256×47 | titles, slanted **[H]** |
| `FE.TRK` | 3 | 12: digits | 168×20 | numbers of the vehicles, slanted **[H]** |
| `FE.TRK` | 4 | 79: letters, digits, some signs | 256×32 | names, tables and messages **[H]** |
| `GLBLDATA.PSX` | 1 | 96: ASCII | 256×46 | pause menu and messages **[H]** |
| `GLBLDATA.PSX` | 2 | 96: ASCII | 256×32 | small texts of the HUD **[H]** |
| `GLBLDATA.PSX` | 3 | 12: digits, N, R | 136×14 | speed and gear **[H]** |
| `GLBLDATA.PSX` | 4 | 7: 1 2 3 G O ! | 160×27 | start signal **[H]** |
| `GLBLDATA.PSX` | 5 | 44: letters, digits, some signs | 248×28 | laps, times and results **[H]** |
| `GLBLDATA.PSX` | 6 | 6: digits | 88×18 | place **[H]** |

## Screens **[E]**

`.LSC`, 320×256 (the three of the hints 320×240). Each track has three, and the
frame counter chooses one ([TRACKS.md](TRACKS.md)). On all of them stand the name
of the track on a plate at the upper right and the word for loading below the
middle; they are pictures, not texts.

| File | What it shows |
|---|---|
| `CW/OPENING/LEGAL.LSC` | logo of the game over a dark street, copyright line |
| `CW/FEND/FELD.LSC` | two cars, logo of the game, copyright line; on the way back to the menus |
| `CW/HELPSCRN/HELP1.LSC` | analog controller with what each button does |
| `CW/HELPSCRN/HELP2.LSC` | digital controller with what each button does |
| `CW/HELPSCRN/TIPS1.LSC` | hints: tyre, rocket, shield, joker |
| `CW/HELPSCRN/TIPS2.LSC` | hints: shockwave, hammer, fuel, oil |
| `CW/HELPSCRN/TIPS3.LSC` | hints: twister, freeze, storm, and how to get away from them |
| `CW/LOCGR/GR1A.LSC` | tunnel with blue tiles, a car from behind |
| `CW/LOCGR/GR1B.LSC` | fork of the road between rocks |
| `CW/LOCGR/GR1C.LSC` | bend at a slope, a car lying on its side |
| `CW/LOCGR/GR2A.LSC` | violet car from the front, forest road |
| `CW/LOCGR/GR2B.LSC` | bend with guard rails in the forest |
| `CW/LOCGR/GR2C.LSC` | violet car from the front, mountain behind |
| `CW/LOCGR/GR3A.LSC` | road along a rock face, five cars |
| `CW/LOCGR/GR3B.LSC` | dip in the road between dark trees |
| `CW/LOCGR/GR3C.LSC` | bend below a high rock face |
| `CW/LOCMC/MC1A.LSC` | city motorway by night with a green sign |
| `CW/LOCMC/MC1B.LSC` | black car from behind, skyline |
| `CW/LOCMC/MC1C.LSC` | black car from behind on the motorway |
| `CW/LOCMC/MC2A.LSC` | black car from the side under the night sky |
| `CW/LOCMC/MC2B.LSC` | black car at a red and white wall |
| `CW/LOCMC/MC2C.LSC` | the same car with blue flames from its exhaust |
| `CW/LOCMC/MC3A.LSC` | containers in the port under the moon |
| `CW/LOCMC/MC3B.LSC` | white car in the air over containers |
| `CW/LOCMC/MC3C.LSC` | white car in the air over a red and white wall |
| `CW/LOCSE/SE1A.LSC` | orange car inside a hen house |
| `CW/LOCSE/SE1B.LSC` | cars in the air over a country road |
| `CW/LOCSE/SE1C.LSC` | car in the air among flying boards |
| `CW/LOCSE/SE2A.LSC` | three cars close together |
| `CW/LOCSE/SE2B.LSC` | car in the air before a brick building |
| `CW/LOCSE/SE2C.LSC` | railway bridge, along the track |
| `CW/LOCSE/SE3A.LSC` | entrance of the pig park |
| `CW/LOCSE/SE3B.LSC` | petrol station at a bend |
| `CW/LOCSE/SE3C.LSC` | big wheel and roller coaster behind the road |
| `CW/LOCBB/BB1A.LSC` | cars on the grass at a fence |
| `CW/LOCBB/BB1B.LSC` | cars on a junction |
| `CW/LOCBB/BB1C.LSC` | cars between white dunes |
| `CW/LOCBB/BB2A.LSC` | striped tents on the beach |
| `CW/LOCBB/BB2B.LSC` | car in the air over a road in the dunes |
| `CW/LOCBB/BB2C.LSC` | crash in the town |
| `CW/LOCBB/BB3A.LSC` | dunes beside the road |
| `CW/LOCBB/BB3B.LSC` | cars on the sand along a wall |
| `CW/LOCBB/BB3C.LSC` | cars in the town between palms |
| `CW/LOCBL/BL1A.LSC` | bend between rocks, castle wall above |
| `CW/LOCBL/BL1B.LSC` | car under stone arches |
| `CW/LOCBL/BL1C.LSC` | crash under stone arches |
| `CW/LOCBL/BL2A.LSC` | cars in the western town |
| `CW/LOCBL/BL2B.LSC` | the same place, more cars |
| `CW/LOCBL/BL2C.LSC` | two cars between yellow slopes |
| `CW/LOCBL/BL3A.LSC` | red and blue car from behind in the canyon |
| `CW/LOCBL/BL3B.LSC` | the same car in the dark of a cave |
| `CW/LOCBL/BL3C.LSC` | cars on a hilly road |
| `CW/LOCMG/MG1A.LSC` | cars in an old street at dusk |
| `CW/LOCMG/MG1B.LSC` | cars in a street with balconies |
| `CW/LOCMG/MG1C.LSC` | the same street, one car |
| `CW/LOCMG/MG2A.LSC` | sports car from behind on the country road |
| `CW/LOCMG/MG2B.LSC` | the same car with flames from its exhaust |
| `CW/LOCMG/MG2C.LSC` | the same car before a white fence |
| `CW/LOCMG/MG3A.LSC` | cars before an old building by night |
| `CW/LOCMG/MG3B.LSC` | swamp by night with a ramp |
| `CW/LOCMG/MG3C.LSC` | cars in the swamp by night |
| `CW/LOCJT/JT1A.LSC` | dark indoor bowl, three cars |
| `CW/LOCJT/JT1B.LSC` | dark indoor bowl, one car |
| `CW/LOCJT/JT1C.LSC` | dark indoor bowl, two cars and a lamp |
| `CW/LOCJT/JT2A.LSC` | car from below, in the air over ruins |
| `CW/LOCJT/JT2B.LSC` | inside a cave |
| `CW/LOCJT/JT2C.LSC` | car in the air before the sky |
| `CW/LOCJT/JT3A.LSC` | cars beside a fountain |
| `CW/LOCJT/JT3B.LSC` | three cars in the arena |
| `CW/LOCJT/JT3C.LSC` | crash in the arena |
