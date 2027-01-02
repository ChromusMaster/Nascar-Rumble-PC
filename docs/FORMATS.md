# NASCAR Rumble file formats (SLUS-01068)

Descriptions obtained by reverse engineering the user's copy and, where
noted, validated against what the original program produces at run time. No
game data accompanies this document — only the structure.
Confidence: **[V]** validated against the running original; **[E]** structure
confirmed on every file of the disc; **[H]** hypothesis not yet confirmed.

## Disc images

The engine reads `.cue`/`.bin` (one or several files, data and CD audio
tracks), `.iso` (2048-byte sectors) and **CHD** (MAME "Compressed Hunks of
Data", version 5), with its own code in `src/disc/` — no library is used.

### CHD version 5 **[V]**

| Part | Structure |
|---|---|
| Header (124 bytes, big-endian) | `"MComprHD"`, length, version 5, four compressor FourCCs, logical size, map offset, metadata offset, hunk size, unit size, SHA-1s (raw, combined, parent) |
| Map (compressed CHDs) | 16-byte header (compressed length, first offset (48-bit), CRC-16, bits for lengths / self references / parent references), then a bit stream: a canonical Huffman code of 16 symbols (lengths sent with a small run-length scheme) gives each hunk's type, with run codes; then lengths, CRC-16 and references. The CRC-16 of the rebuilt 12-byte entries must match the header |
| Metadata | chain of entries (`tag`, flags + 24-bit length, next offset); a CD has one `CHT2` text per track: `TRACK TYPE SUBTYPE FRAMES PREGAP PGTYPE PGSUB POSTGAP` |
| Hunks | runs of 2448-byte frames (2352 sector + 96 subcode); each track starts on a multiple of 4 frames |

CD codecs: `cdlz` (LZMA), `cdzl` (deflate) and `cdfl` (FLAC, audio). A CD
hunk is: one bit per frame saying that its sync pattern and ECC were dropped
(they are rebuilt from ECMA-130: Reed-Solomon P and Q parity, the header
counted as zero in Mode 2), the compressed length of the sector data (2
bytes; 3 when the hunk is 64 KiB or more), the sector data, then the subcode
with deflate. LZMA streams have no header (lc 3, lp 0, pb 2); FLAC frames
have no stream header and hold big-endian 16-bit stereo samples (CHD stores
CD audio big-endian; the engine serves it little-endian, like a `.bin`).
Every hunk is checked against the CRC-16 (CCITT, initial `FFFF`) of the map.
Not supported: parent (delta) CHDs, versions before 5, zstd (`cdzs`).

Validation (2026-12-22): the user's disc converted with MAME's `chdman`
0.289 (default codecs, and deflate only) gives the same 111,075 raw sectors
as the `.bin`, ECC included; `nrtool verify` 108/108; the game tests from the
CHD reproduce the reference checksums. `tests/data/chd_synth.chd` (synthetic,
made by `tests/data/gen_chd_synth.py`) covers LZMA, FLAC, Mode 1 ECC, padding
and a stored pregap in the unit tests (last run 2026-12-30: pass, also with
AddressSanitizer; the 70 `.LSC` screens of the disc decode too).

The layout follows MAME's CHD format; the decoders were written for this
project from the public specifications (LZMA by Igor Pavlov, FLAC RFC 9639,
DEFLATE RFC 1951, ECMA-130). The RecompOne project's CHD reader was read for
reference; no code was copied.

## Disc

A single MODE2/2352 data track (111 075 sectors), every file in Form 1. There
are no CD-DA audio tracks and no XA-ADPCM sectors **[E]** (re-checked on a dump: 111075 sectors, all Mode 2, 154 Form 2, none with the XA audio flag). The engine still supports both for other discs.

| Type | Count | Contents |
|---|---|---|
| `SLUS_010.68` | 1 | PS-X executable (entry `800A5440`, loaded at `80010000`, 0x9F800 bytes; PsyQ libraries 1997–98) |
| `SYSTEM.CNF`, `DUMMY.DAT` | 2 | boot configuration; padding |
| `GLBLDATA.PSX` | 1 | CTRL/SHOC container with global data (172 CTRL groups from `0x3C024`, every `0x12000` bytes) **[E]** |
| `*.TRK` | 22 | CTRL/SHOC containers of the tracks (models, textures, paths, embedded audio) **[E]** |
| `*.LSC` | 70 | loading/help screens (MDEC) **[V]** |
| `*.WVE` | 5 | EA videos (logos, intro) **[V]** |
| `*.AV` | 7 | EA SWVR streaming audio (music/speech) **[E]** |

The volume was made on 29 December 1999 at 20:47; its files are dated from 2
July to 29 December 1999, most of them from 21 to 23 December, the executable
last **[V]**.

Folders: `CW/ABOUTEA`, `CW/FEND`, `CW/HELPSCRN`, `CW/OPENING` and `CW/LOC*`
(7 locales).

## CTRL/SHOC container (`.TRK`, `GLBLDATA.PSX`) **[E]**

A sequence of blocks. Each block starts with a FourCC stored as a
little-endian `u32` (the bytes appear reversed in the file: `LRTC` = CTRL),
followed by the block's total size (`u32`).

| Block | Structure |
|---|---|
| `CTRL` | group header (0x18 bytes); `+0x14` = group size |
| `SHOC` | `+0x08`, `+0x0C` zero; `+0x10` subtype FourCC |
| `SHOC/SHDR` | resource header: `+0x14` version, `+0x18` type (FourCC), `+0x1C` id, `+0x20` data size |
| `SHOC/SDAT` | data from `+0x14`, appended to the current resource until its size is reached |
| `FILL` | padding up to the next `0x6000`-byte boundary; if fewer than 8 bytes remain, only the 4-byte tag is present |
| `SWVR`, `VAGB`, `VAGM`, `SYNC` | embedded audio (see `.AV`) |

Resource types, by what the loader (`80024710`) does with them (survey of
2026-12-31 with Ghidra):

| Type | Content | |
|---|---|---|
| `Cpag` | texture page ([below](#cpag--texture-page-v)) | [V] |
| `Ctrk` | track ([below](#ctrk--track-e-centre-line-v)) | [E] |
| `Cobj` | model: vehicles ([VEHICLES.md](VEHICLES.md#resources-on-the-disc-e)), trophies ([TROPHIES.md](TROPHIES.md#trophies-v)), things on the road | [E] |
| `Ceng` | engine sound of a vehicle (byte 3 is the bank, [VEHICLES.md](VEHICLES.md#handling-e)) | [E] |
| `Ctos` | table of the streams of the `.AV`: offset, size, speech event ([SPEECH.md](SPEECH.md#clips-and-events)); in `GLBLDATA.PSX` and `FE.TRK` the offsets of the 171 vehicle groups | [V] |
| `RPNS` | shared scripts of the track ([TRACKS.md](TRACKS.md#scripts-of-a-track-e)) | [V] |
| `Cact`, `Csac` | an actor of the track; what produces more of them | [E] |
| `Cnet` | paths of the computer's cars: nodes of 12 bytes, up to three ways on from each | [E] |
| `Cctr` | mark in the loading: 0 the start of the track is in, 1 everything is | [E] |
| `rscB`, `rscE` | begin and end of a vehicle group | [E] |
| `TxtR` | menu texts by number ([TEXTS.md](TEXTS.md)) | [V] |
| `TkFE` | small model of a track for the menus | [E] |
| `McIc` | icon of the save ([SAVES.md](SAVES.md)) | [E] |
| `Cfnt` | font ([TEXTURES.md](TEXTURES.md#fonts-cfnt)) | [E] |
| `Bmdc`, `Gmdc` | backgrounds and pieces of the menus ([TEXTURES.md](TEXTURES.md#menus-e)) | [E] |
| `Lmdc`, `Tmdc` | pictures of locales and tracks for the menus ([TRACKS.md](TRACKS.md)) | [E] |
| `Crle` | side views of the vehicles, and the controllers, for the menus ([TEXTURES.md](TEXTURES.md#side-views-crle)) | [E] |
| `Cshd`, `Cvkh`, `Cvkb` | sound effects: definitions, header and samples of the bank | [E] |
| `Csfx` | visual effects of the race | [H] |
| `Cdcs` | on ten tracks; the loader throws it away | [E] |

A resource header may carry more after `+0x20`: `+0x24`, `+0x28`, `+0x2C`
offsets in `RPNS`, `+0x30` and `+0x34` lengths of two scripts of its own that
start at `+0x38`.

`nrtool ctrl IMAGE FILE` lists the blocks and resources.

Inside a resource, `Cpag` and `Ctrk` are again a sequence of sub-chunks:
reversed FourCC, `u32` total size (header included), data.

### `Cpag` — texture page **[V]**

| Sub-chunk | Contents |
|---|---|
| `tReg` | regions, 12 bytes each: `u8 v0, u0, v1, u1` (row first, inclusive, in the 256×256 page), then four `u16`: the palette of the region for each of the four levels. A 256-colour page has one palette for all its regions |
| `PIX4` / `PDAT` | texel indices of a level: 4-bit (two per byte, low nibble first) or 8-bit |
| `CLUT` | palettes of that level: 16 (4-bit) or 256 (8-bit) 15-bit colours each (`bit15` = STP, colour `0000h` transparent) |

`PIX4`/`PDAT` and `CLUT` come in four pairs: 256×256, 128×128, 64×64 and
32×32. Level 0 was decoded region by region with the right colours on every
page of `GLBLDATA.PSX` (171 car paint jobs) and of the tracks (`nrtool cpag`
writes them as PNG). Until 2027-01-01 this table had the corners the wrong way
round, column first, and so had the engine's decoder: regions off the diagonal
came out with the palette of another one. Every texture of the game is listed in
[TEXTURES.md](TEXTURES.md). The smaller levels have the sizes above, but their
region layout is the same, divided by 2, 4 and 8 **[E]**. `PDAT` (8-bit) appears in the track
files (e.g. 2 of the 13 pages of `JT3.TRK`); an 8-bit page may keep its
smallest level in 4-bit (`PIX4` of 32×32 after the `PDAT` levels): level 0
is the 256×256 one (page 10 of `GR1.TRK` failed to decode before
2026-12-23).

### `Ctrk` — track **[E]** (centre line **[V]**)

Sub-chunks: `TCRV`, `TCOL`, `TTEX`, `TTXA` (some tracks), `TSEG` (one per
stretch of track), `THOR`, `TIGR`, `TSUN`. `TCRV` is the centre line: a
4-byte header, then points of 10 bytes `u16 x, s16 y, u16 z, u16, u16` — x
and z are **unsigned** (the large tracks pass 32767), y is the height; × 32
they are world units (the coordinates of the cars, about 675 per metre).
`nrtool ctrk` draws it (e.g. `JT3.TRK`: 114 points, an oval; `BB1.TRK`: 970
points).

#### `TSEG` — road and scenery mesh **[V]**

| Offset | Contents |
|---|---|
| `0x00` | `u32` x, y, z: origin of the stretch, in units of 16 world units |
| `0x0C` | 4 × `s16`: extents (x and z are twice the largest vertex value) |
| `0x14` | 2 × `u16`: indices of the `TCRV` points the stretch covers |
| `0x18` | `u8` groups, `u8` vertices (V), `u8` faces (F), `u8` A, `u8` B, 3 bytes |
| `0x20` | group start offsets (up to 20 bytes), `u32`, two 4-byte fields |
| `0x44` | A records of 8 bytes, then B records of 4 bytes **[H]** |
| then | V vertices, `u32` each: **y = bits 0–9, z = bits 10–20, x = bits 21–31**, in units of 64 world units from the origin |
| then | F faces of 10 bytes: 4 vertex indices (`u8`; a triangle repeats one; corners in order around the face), 4 colour table entries, `u16` texture record and flags (["In memory"](#in-memory-the-track-and-the-models-v)) |

World position of a vertex = (origin + 4 × field) × 16. Validation
(2026-12-22): on race frames, the camera-relative vertices the game sends to
the geometry coprocessor (logged with `--gte-log`) match decoded vertices
exactly, integer for integer; the decoded vertices projected with the
camera of `docs/RAM_MAP.md` land on the road edges, rails and rock faces of
the screenshot; every face of the 21 race tracks indexes its own vertices
(`nrtool ctrk-obj` exports a track as OBJ: GR1 has 118 stretches, 17,228
vertices, 27,784 triangles). `TTXA` lists the textures that flow (water;
[TEXTURES.md](TEXTURES.md#moving-textures-e)). Not decoded yet: `THOR` (horizon),
`TIGR`, `TSUN` (sun direction), the scenery objects (`Cobj`).

#### `TTEX` — texture regions of the mesh **[V]**

Records of 12 bytes: the u, v (`u8`) of the four corners of a region of a
256×256 texture page, then a `u32` whose low byte is the page: the `Cpag`
resources of the same file in order, 0 = the first (`GR1.TRK`: 1,559
records on pages 0–9). A `TSEG` face names its record with the low 11 bits
of its last `u16` (the higher bits are flags **[H]**). Checked on 2026-12-23
by drawing Gold Rush 1 from above with the mean colour of each face's
region: road grey, rock faces and their ledges, grass and the buildings of
the town fall where the race shows them; every face of the track found its
record. `nr_ctrk_textures` reads them; the 3D audio turns their colours into
surface materials ([AUDIO.md](AUDIO.md)).

#### `TCOL` — colour table **[V]**

Not collision: `u32` 0, then 256 colours of 4 bytes (`r, g, b, 0`). The
four bytes of each face that sit before its texture field are indices into
it: the colour of each corner.

### In memory: the track and the models **[V]**

Found on 2026-12-27 with Ghidra 12.1 on a dump of the RAM during a race (the
drawing routines `80015F4C`, `800162D4`, `80015B74`, `80015A14`, `80015A88`
for the models; `8006327C`, `80062DE0`, `800637BC` for the track). Only the
layout is recorded here. `src/app/gamescene.c` reads it; drawn from this
description, the race looks as the console draws it on four tracks.

**Track record**, pointer at `800AF8D8`:

| Offset | Contents |
|---|---|
| `+0x00` | colour table (`TCOL`): 256 × `r, g, b, 0`, 128 = the texture as it is |
| `+0x04`..`+0x10` | texture records (`TTEX`) for the four sizes of every page: whole, 1/2, 1/4, 1/8 |
| `+0x18`, `+0x1C` | backdrop; grid for the collisions |
| `+0x20`, `+0x3C` | `s16` number of stretches; pointers to them |

A loaded texture record holds three words: uv of corner 0 and palette, uv of
corner 1 and texture page (the values of a GPU packet), uv of corners 2 and
3.

**Stretch**: `+0x00` vertices, `+0x04` faces, `+0x08` origin (3 × `s32`, 16
world units), `+0x21` and `+0x22` number of vertices and faces, `+0x25`..`+0x27`
how many stretches to draw ahead and behind and a mask for the backdrop,
`+0x40` two bytes per face for the collisions (edges; bits 4–5 of the second
one = surface), `+0x48` the four surface codes of the stretch: 0 = road, rock
and walls, 11 = loose ground, 255 = nothing drives there.

**Face** (10 bytes): 4 vertices in order around it, 4 entries of the colour
table in the same order, `u16`: bits 0–10 texture record, bit 11 one colour
(the first) for the whole face, bit 13 drawn over the faces it lies on, bit
15 semi-transparent, bits 12 and 14 how high a car may be above the face: none
24 m, 14 6 m, 12 6 m reached little by little, both 4.5 m. The console draws a quad as the triangles 0 1 3 and 1 2 3.

**Models drawn**: the word at `800AF56C` points to a work area; `+0x984` is
the `s16` number of models in the picture and `+0x988` the list of their
records. The record of a car's model lies at `+0x30` of the race object. The
wheels are models of their own, placed while the car is nearer than about 41 m;
the body the game draws beyond that has them painted on.

| Offset in the record | Contents |
|---|---|
| `+0x00` | model (the game exchanges it for a simpler one when it is far away) |
| `+0x04`, `+0x28` | orientation 3 × 3 `s32` (1.0 = `0x10000`) and place |
| `+0x48`, `+0x4A` | `s16` detail level; flags (bit 6: draw the reflection layer) |
| `+0x4C`, `+0x54` | `s16` height of the ground (16 units); colour of the reflection |
| `+0x58` | light: GTE control words 8–12 (directions) and 16–20 (colours), ambient, base colour at `+0x2C` |
| `+0x5C`, `+0x80` | the same orientation and place seen from the camera |

The light of a car's body begins the record of how the car drives, which also
holds its wheels:

| Offset | Contents |
|---|---|
| `+0x40` | 4 pointers: the records of the models of the wheels, from the front right one around the car. Those of a car that is far away keep the place they had last |
| `+0x64` | how far below the origin of the body the wheels sit at rest (185 in a cup car) |
| `+0x144` … `+0x150` | `s32`: distance between the axles; from the weight to the rear one, to the front one; half the distance between two wheels beside each other. The origin of the body lies 28 units behind the weight |

Compared with 20,000 wheels the game placed, on cup cars, trucks, legends and
the ten bonus vehicles: 1 cm apart along the car and across, 4 to 9 cm in height (the springs).

**Model** (starts with the bytes `IGD5`):

| Offset | Contents |
|---|---|
| `+0x0B`, `+0x0C` | normals used for the reflection; detail levels |
| `+0x14` | shadow: `+0x04` faces, `+0x08` and `+0x09` number of vertices and faces, `+0x0C` vertices |
| `+0x1C`, `+0x20` | tables of vertices and normals: `s32`, then a pointer per level to `s32` count and count × 4 `s16` (x, y, z, 0). Vertices in world units, normals 4096 = 1. A model without light (the funnel of the tornado, the rings of the prizes) has 0 normals |
| `+0x24` | `s32` count and the faces |
| `+0x2C` | 12 × `u8`: vertices of the lamps, 255 = none |

**Face of a model** (24 bytes): a word with the GPU command in bits 0–7 (bit
1: blended where its texels say so, set by the game while a prize such as the
shield works on the car, together with other texture records; bit 4: a normal
per corner), bit 16 reflection layer, bit 17 lit, bit 18 stronger
reflection; three words as in a texture record; 4 vertices (a triangle
repeats the third); 4 normals, or one normal and a colour. A stock car has
166 vertices, 180 faces and 112 normals.

### Car roster (in the executable) **[V]**

56 records of 12 bytes at `800AA5EC` (file offset `9ADEC` of `SLUS_010.68`):
`u32` pointer to the name, `u16` number, `u8` model, `u8` rating, `u8` how
readily the driver blocks, 3 bytes of 0. All of them are in
[VEHICLES.md](VEHICLES.md#roster-v).

Corrected on 2026-12-31: this section gave 32 records from `800AA700`, which
is record 23 of the 56, and called the last byte "class". `nrtool cars` lists
all 56 since then.

These three structures were first described by the
[nascar-rumble-modsdk](https://github.com/andreigor17/nascar-rumble-modsdk)
project; they were checked again on the user's disc with this engine's own
decoders (`src/formats/eares.c`), which added the 8-bit `PDAT` pages and the
unsigned track coordinates.

## `.LSC` — still screens **[V]**

```
u32 sizeA, u32 sizeB
part A (sizeA bytes): u16 width, u16 height, BS v2 frame (8-byte header + bitstream)
part B (sizeB bytes): same
```

In all 70 files the parts are 160×256: A is the left half and B the right half
of a 320×256 picture. The game decodes it with the MDEC in 24-bit and converts
it to 15-bit in VRAM with a deterministic **4×4 ordered dither** (depends only
on `x&3`, `y&3`); the approximate matrix
`[[0,2,-1,1],[4,-2,3,-3],[-1,1,0,2],[3,-3,4,-2]]` reproduces ~99.5 % of the
pixels **[H]** as to its exact form. `nrtool lsc` writes a 24-bit PNG without
that dither.

Quantisation table used by the game for Y and UV (zig-zag order):
`2,16,16,19,16,19,22,22,22,22,22,22,26,24,26,27,27,27,26,26,26,26,27,27,27,29,29,29,34,34,34,29,29,29,27,27,29,29,32,32,34,34,37,38,37,35,35,34,35,38,38,40,40,40,48,48,46,46,56,56,58,69,69,83`
(the standard MPEG-1 intra matrix, also the PsyQ libraries' default), with the
standard scale table.

## `.WVE` — EA video **[V]**

A sequence of blocks with a readable FourCC and a **big-endian** size:

| Block | Contents |
|---|---|
| `VLC0` | 0x1C8 bytes: table of 0xE0 MDEC values (`u16`) defining EA's variant of the BS coding (replaces the standard table) |
| `MDEC` | video frame: width, height, frame number (BE) and BS frame in EA format |
| `au00` / `au01` | SPU-ADPCM audio in 16-byte blocks (left channel, then right), pitch `0x0800` = 22 050 Hz |

The intro (`INTRO.WVE`) has 567 `MDEC` frames and an `au00` block every four
frames: 15 frames per second of video, streamed from the disc in bursts of
about seven sectors. The game decodes each frame as soon as its sectors
arrive, so playback speed depends on CD interrupts being serviced on time
(see [NATIVE.md](NATIVE.md)).

## `.AV` — streaming audio (EA SWVR) **[E]**

Groups aligned to `0x6000` bytes:

| Block | Structure |
|---|---|
| `SWVR` | 0x24 bytes; stream name at `+0x14` (e.g. `xxx.stream`) |
| `VAGB` | mono clip: SPU-ADPCM data from `+0x18`; the last block has the end flag (1) |
| `VAGM` | music block: `+0x14 u16` total blocks, `u16` index; `+0x18 u32` bytes per channel; data from `+0x1C`, left channel then right |
| `FILL` | padding up to `0x6000` |

The sample rate is **not** stored in the headers: the game sets it when
programming the SPU. The music stream of a track (`VAGM`) plays at SPU pitch
`052Ch`, **14,262 Hz** **[V]**: measured on this engine by replacing the music
of `GR.AV` with test tones and reading their frequency in the SPU output
(440 Hz came out at 439.75 Hz). The speech clips (`VAGB`) play at pitch
`0400h`, **11,025 Hz** **[V]** (2026-12-31: one clip followed from its event to
the SPU voice; it lasted as long as its size gives at that rate). `nrtool
swvr-wav` writes 22 050 Hz by default.

Each `.AV` holds one music stream (named like `dRush_F4.stream`) and many
mono speech clips, each after its own `SWVR` header. What each clip is and
when the game plays it: [SPEECH.md](SPEECH.md).

## BS coding (MDEC) **[V]**

- Sony standard v1/v2: Huffman codes publicly documented (psx-spx).
- EA variant: the same 224 code lengths, in its own index order, mapped to the
  0xE0 MDEC values of `VLC0` (or of the default table built into the
  executable, read at run time from the user's image).
- Details of the game's decoder in [NATIVE.md](NATIVE.md).

## Game timing variables (run-time observation) **[V]**

Not a file format, but documented here for the physics-step work:

| Address | Meaning |
|---|---|
| `gp+0x654` (`800AF738`) | tick counter, advanced by 5 every video field (300 Hz) |
| `gp+0x634` (`800AF718`) | tick value at the previous game frame |
| `gp+0x5FC` (`800AF6E0`) | step handed to the simulation: average of the last four frame times (in ticks, remainder carried), clamped to 25 |
| `gp+0x5D4..0x5DA` | history of the last frame times and the carried remainder |
| `gp+0x644` (`800AF728`) | game frame counter of the race loop |
| `800269C0` | race frame-timing routine (wait, measure, average, then call the vehicle/camera updates with the step) |
| `80074860` / `80074AC8` | **[H]** replay: read / record the step of each frame (a recorded step makes the frame routine wait for exactly that step) |

### SLUS-01068 race paths (NTSC-U)

These are runtime addresses and byte offsets, not disc offsets. These
routines run through the instruction-level models (`src/native/step.c`),
decoded from the user's disc; the repository keeps only their addresses
(`MODEL_ONLY` in `scripts/gen_steps.py`) and the CRC32 of their code. The
findings below describe the 5,600-frame race.

| Entry | Role | Layout and observed behavior |
|---|---|---|
| `80016190` | Rendering, scaled projection | Input stride 8, signed x/y packed at +0 and z at +4. The shift argument is at sp+16. Scratch bytes 4/5 provide half extents. Loop `800161CC` keeps one prefetched pair. Output stride 8, screen xy at +0 and depth at +4, plus one separate flag byte per vertex. A rejected projection writes flag 1 only. |
| `800447B8` | Rendering, textured sprite | The arena cursor at `800AF5F0` moves down by 20 bytes. The floor and fallback are at `800AF5E8` and `800AF5E0`. The descriptor at gp+0x20C provides a byte lookup at +0x20 and a pointer at +0x10 to 11-byte records. Record fields include width/height +2/+3, u/v +4/+6, signed advance +8 and signed xy offsets +9/+10. Packet fields are tag +0, RGB/command +4, xy +8, uv +12, CLUT +14, width/height +16. |
| `80090984` | Utility, localized text lookup | gp+0x86C points to the context. +0x1E0 holds the text buffer pointer, +0x1E8 its 16-bit size. Search decimal ID, space, payload, NUL. The result points past the space or is zero. A registered translation hook takes precedence. |
| `80094510` | Rendering, ordered dithering | Signed group count at argument 3 +6. Each group converts 48 packed BGR bytes to sixteen 16-bit pixels with bit 15 set. gp+0x894 points to the 256-byte threshold pattern and gp+0x898 to the quantization table. Observed scratch addresses are `1F800000` and `1F800100`. In-place conversion reads the group before committing it. |
| `8009AB20` | Controller / serial I/O | Controller context +0x3C points to the response buffer, +0x44 indexes it, +0x45 counts transfers, +0xE8 is a mode byte. SIO0 at `1F801040`, I_STAT bit 7, timer 2 at `1F801120/24/28`. Mode reads clear flags. Start and timeout values are at `800B91B4/B8`. Calls into the two timeout helpers remain separate. |
| `8009FD20` | CD-ROM DMA | Pointer table `800AC910..800AC92C` selects CD ports, bus configuration and DMA channel 3. The trigger ends a batch. The poll at `8009FDF4` reads CHCR bit 24 at `1F8010B8`. Only full iterations are batched. |

The scheduler takes the current CPU slice before a DMA write can request
an earlier completion. The channel 3 busy flag remains latched until
dispatch. The native CHCR poll charges only complete iterations up to
the slice boundary, leaving the remaining instructions to the CPU. Its
first iteration includes instruction cache fills, then each warm poll
costs eight cycles. A poll inside an interrupt handler leaves the outer
routine's pending stall and return PC untouched. This is a read-only
optimization. It does not change event delivery for other devices.

An experiment that shortened every active slice to the newly scheduled
DMA deadline produced race CRC `F04973B9`. The adopted implementation
preserves the existing dispatch schedule and both golden CRCs. This
establishes agreement with the current core, not physical bus timing.

### Additional race blocks

The PCs below are native entry points inside the functions listed in
the first column. Other branches and callees can still execute in MIPS.
Offsets are in hexadecimal.

| Function | Native PC suffixes | Observed operation and layout |
|---|---|---|
| `80065844` | `65A08`, `65AA8`, `65B00`, `65D84`, `65D94` | Terrain stream and edge selection. Bit 7 of the stream byte selects a face. Low 7 bits index 10-byte records via s2+04. Equal bytes at record+02/+03 indicate three edges, otherwise four. Two-bit edge codes come from the table at s2+40, stride two, cached at sp+48. |
| `8009EC9C` | `9EEB8`, `9EF64`, `9F020` | CD command wait and retry. Signed deadline at `800BB650`, retry count at `800BB654`, status halfword at `800ACA0A`. Leave callbacks and timeout handling at their original boundaries. |
| `80056C6C` | `58AC0`, `58BC4` | Signed response and history updates. Compare against s1+290, constrain the signed value at a1+410 against a1+400, and update a1+2C4. Multiply/divide and exceptional paths remain separate. |
| `80076A1C` | `76BC8`, `76D10` | Opposite XYZ endpoints. Signed halfwords at +00/+02/+04 are scaled by 16 and added to the origin. Signed bytes at +06/+07/+08 are doubled. The view pointer at `800AF6D4` supplies XYZ at +60/+64/+68. Stack temporaries are at +10 and +20, with different costs in scratchpad and main RAM. |
| `8009B7CC` | `9B7CC` | Serial timeout. Timer 2 counter/target/mode reads occur at their load cycles. Handle wrap, zero target, divide-by-eight mode and the side effects of reading status. Defer when timer interrupts or an outstanding stall require original execution. |

### BS decoder timing audit

The two 5,600-frame profiles use the same input script and original physics
step. Both boot CRCs are `9B2E1255`. An observer at `8009905C` compared
each original call against a native decode on copied RAM. All 587 output
buffers and return values matched. The original first call started at
cycle 15,293,801 and returned 728,764 cycles later, including interrupts.
The stock charge was 668,384 cycles. The first VRAM difference was at
frame 35, and the sector counts first differed at frame 340.

To separate timing from output, a diagnostic build ran the original BS
code on a copy of the entry state, with interrupts masked on that copy,
until the return PC. It compared RAM, scratchpad and v0 to the native
routine, then used the original output in the live run. The live scheduler
continued to handle interrupts. Only the cost was varied between A and B.
A third run varied the instruction cache state instead.

| Diagnostic | Output | Scheduler charge | Caller cache | Final VRAM CRC | CD sectors |
|---|---|---|---|---|---:|
| A | MIPS | 200 + 33 per output halfword | unchanged | `50A0F62F` | 12,820 |
| B | MIPS | measured MIPS cycles per call | unchanged | `B44C90EC` | 12,813 |
| C | MIPS | same as A | copied from MIPS decoder | `E04D27AF` | 12,821 |

Each diagnostic compared 587 calls with zero data mismatches. Changing
the charge alone reproduced the zero-override result. The cache experiment
also demonstrates timing sensitivity. The stock golden CRC is a regression
target for the current decoder model, not a hardware capture. Do not
retime the interpreter or rewrite the goldens to force these runs to agree.

On 2026-12-21 the scheduler changed for another reason: an event scheduled
during a CPU slice now ends the slice, so it is dispatched right after the
instruction that reaches it instead of at the end of the slice (needed for
native routines to run across events, see
[NATIVE.md](NATIVE.md#event-horizon-2026-12-21)). The goldens were updated
for that change, and the run without overrides then also ended on the new
`race5600` value.

### Private strict race validation

Use two separate local build directories outside the checkout. Do not
publish either directory. The map, generated C and linked strict executable
contain disc-derived code. Keep the input script and profiles under the
ignored build/re_analysis directory.

1. Configure the ordinary headless build with -DNR_CAPTURE_LOCAL_CODE=ON.
   Set NR_CAPTURE_LOCAL_CODE in the environment to a fresh absolute map
   path and run nrengine_headless --profile-race capture.tsv --input-script
   race.txt DISC with the reference script. Unset the variable afterwards.
2. Configure a second build with -DNR_RACE_AOT_MAP=ABSOLUTE_MAP_PATH and
   -DNR_BUILD_SDL=OFF. Build only nrengine_headless. The generator rejects
   conflicting words at a site and unsupported operations. Each compiled
   page reads live operands and computes branches. The map stores neither
   execution order nor results. Unknown or modified code halts execution.
3. Repeat the profile as strict.tsv. Run scripts/race_metrics.py GHIDRA_DIR
   strict.tsv --aot-reference capture.tsv. The report requires both golden
   CRCs and checks every compiled site, override and sector summary against
   the paired run. The aot_total and aot rows count translated operations.
   Only pc rows contribute to interpreted hotspots.

The strict build excludes the CPU interpreter. It retains guest registers,
load and branch delays, cache timing, device models and HLE. Handwritten
override declines return to compiled operations. Coverage applies only to
the profiled route. A zero interpreter count does not measure speed or
the fraction of game logic rewritten as high-level C.

### Serial controller exchange and audit

The exchange context holds a 32-bit guest buffer pointer at +60, a byte
index at +68 (255 suppresses the store), a wrapping byte counter at +69
and a byte tested by the serial path at +232. The 40-byte stack frame
saves the outer return address at +32. Internal calls can overwrite the
live link. Sector and mesh routines also use the link as temporary data.
Their saved links are at +56 and +36 respectively. The response limiter
runs inside a 224-byte frame with the link saved at +220.

PadWait reads timer 2 mode, count and, on rollover, target. Mode reads
clear status flags. The divider is bit 9. Interrupt status bit 7 ends
the serial wait. The active CPU dispatch limit bounds the poll even if
another device has made next_event due. A pending outer stall retains
its PC and cycle debt. A short slice may finish one indivisible timer
read with a delayed result. The manual continuation preserves the load
and branch delays for the observed zero-target, undivided timer mode.
Other interrupted modes may still need translated code. No DMA deadline
or global dispatch policy changes. PadStart and PadFinish require room
for their RAM accesses and can still decline short slices.

For an instrumented strict build, add -DNR_AUDIT=ON to the private AOT
configuration. Use the single-threaded headless runner. In the ignored
build/re_analysis directory, set NR_REFUSALS and NR_HARDWARE to absolute
paths ending in RUN_refusals.tsv and RUN_hardware.tsv. Use RUN.tsv for
the race profile. Unset both variables for the paired ordinary run.
From the checkout root run these commands with the actual paths and run
name substituted.

    python -B scripts/race_metrics.py GHIDRA_DIR build/re_analysis/RUN.tsv --aot-reference build/re_analysis/PAIR.tsv
    python -B scripts/race_audit.py GHIDRA_DIR RUN

Use --reference on the second command for the before_pad subdirectory.
Owners are sets of Ghidra function entries. Shared and unmapped sites
have separate buckets and each dynamic step contributes once. Hardware
rows count bus transactions by width and direction, excluding direct
device helpers. The memory inventory covers documented fields only.

Refusal rows include the failed guard, one-based frame, stack pointer,
return address and candidate call site (link minus eight). The cost ends
at the next observed visit to the return PC. The interval can include
interrupts and nested calls. Costs overlap and must not be summed.
Censored rows stop at the last frame. A link is evidence, not a complete
call stack. Use the paired profiles to measure exclusive changes.

For the manual-only runtime check, use nrengine_headless --strict-manual
OUTPUT.tsv --input-script race.txt DISC. A missing manual implementation
halts before either CPU backend executes, with the frame, PC, live link
and reason. Exit status 3 indicates a halt. Use a fresh output filename.

### Seven race hotspots and missing Ghidra sites

All seven functions have partial C99 coverage. A native handoff can return
to translated code inside the same function. Count remaining operations
by static owner and keep the original Ghidra export immutable.

| Owner | Observed operation and handoff |
| --- | --- |
| 8001C948 | Poll a completion byte at GP + 0x530. A warm poll takes nine cycles. Stop at the dispatch boundary. Saved link at SP + 24. |
| 800A3F64 | Watchdog calls the video timer and compares a signed deadline and retry counter. Keep timeout recovery separate. Saved link at SP + 24. |
| 80098A30 | Buffered distance uses a context at GP + 0x8B4. Subtract sector positions at +0x448 and +0x440, scale by 2048 and subtract the byte offset at +0x444. Leave negative distance and refill paths separate. Saved link at SP + 28. |
| 8009E1F0 | Select CD bank 1 and sample low three IRQ bits at read completion. Preserve the response FIFO and the forward order of byte copies. Saved link at SP + 40. |
| 80065844 | Resolve two packed terrain indices and classify oriented edges using GTE products. Preserve flags and result registers. Saved link at SP + 124. |
| 80056C6C | Test flags at +0x33A and read a signed halfword at +0x2DC on the observed path. Four selector bytes at +0x63A are copied to +0x63E. Saved link at SP + 220. |
| 80094510 | Split the 16-pixel dither operation at four-pixel boundaries when the event window is short. Preserve lookup pointers, cache charges and in-place read order. |

For missing sites, run scripts/race_unmapped.py GHIDRA_DIR LOCAL_MAP IMAGE
with the local executable payload (without its disc header). For the next
private audit, set NR_UNMAPPED_SITES to the resulting unmapped_sites.tsv
and NR_UNMAPPED_EDGES to a fresh TSV output. Repeat the analysis with
--edges pointing to that output. The histogram must match every observed
executable site. Previous AOT sites may be separated by native execution.
Treat indirect links as candidate owners only. The low-memory vector,
handler and service stubs belong to the local kernel. Two instructions
between mapped sites in 800A49D0 form an interior gap. Do not alter the
reference coverage count based on tentative associations.

### Nested CD command and serial timeout windows

The three CD command continuations use the active CPU dispatch limit.
At least 62 cycles are reserved for the retry comparison, 51 for the
callback status check and 25 for the command flag path. These conservative
bounds include cold instruction-cache fills. The serial timeout requires
155 cycles and retains the individual timer read timestamps. Its mode
read still acknowledges sticky flags. A pending outer stall keeps its
original cycle debt and return PC. Device deadlines remain unchanged.

Tests compare each nested path against the supplied executable at the
minimum accepted window. One cycle below the minimum, refusal must leave
CPU, RAM, timer state and the outer stall intact. Count every attempt,
including refusals, using the same registered entries as the paired run.

### Coverage of the reference script

The reference trace reached 1,199 of 1,594 mapped functions. The other
395 remain unobserved on this route. An entry hit establishes reachability
only. It cannot establish coverage of all branches or game modes.

| Classification outside the exported function ranges | PCs | AOT operations |
| --- | ---: | ---: |
| Local kernel vectors, handlers and stubs | 154 | 5,695,588 |
| Possible owners reached through 13 indirect targets | 303 | 1,626,255 |
| Interior gap in `800A49D0` | 2 | 1,582 |
| Total | 459 | 7,323,425 |

Keep the candidate links in the local analysis. Counting them as new
Ghidra functions would change the denominator between runs.
