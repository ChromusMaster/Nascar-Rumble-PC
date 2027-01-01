# Mods (`mods/` folder)

The `mods/` folder is the engine's extension point for content supplied by the
user. **No file of your disc image is changed**: whatever a mod replaces is
handed to the game in memory while it runs.

Kinds supported in this version: **language** (`mods/Language`), file
replacement, **asset packs** (textures, models, sound effects, music and speech) and
**cheats**. See "Other mods", "Asset packs" and "Cheats" below.

The launcher's own language (menu texts of the launcher) is a separate
setting and does not need a mod; see [CONFIG.md](CONFIG.md).

## Where it lives

`mods/` is searched in the current folder, in the data folder, next to the
executables and (installed versions) in the shared data folder, e.g.
`/usr/share/nrengine/mods`:

```
nrlauncher(.exe)
nrengine(.exe)
nrengine.ini
gamedata/                 (your disc image, optional - see CONFIG.md)
mods/
  Language/
    example-pt-BR/
      text.txt            translated texts
      files/              (optional) replacement files
```

## Turning a language on

Choose it in the launcher: **General → Game language** lists every folder in
`mods/Language`. "Original (English)" uses the game's own texts. The choice is
stored as:

```ini
[game]
language = example-pt-BR      ; folder name in mods/Language
```

## `text.txt`

UTF-8, comments with `#` or `;`. Three sections:

```ini
[options]
accents = ascii        ; default: "ção" becomes "cao" (the game font is ASCII only)
; accents = keep       ; keep Latin-1 bytes (only with a font that has them)

[fe]
; menu texts: number = text
100 = 1 Jogador
200 = Corrida Simples

[exe]
; messages built into the executable: "original" = "translation"
"<original text copied from the template>" = "<translation>"
```

- **`[fe]`** — the game's menus fetch each text by number (resource `TxtR`
  inside `CW/FEND/FE.TRK`). The engine replaces the game's lookup routine
  (`80090984`) with a native version: if the number exists in the
  translation, it returns the translated text; otherwise the original routine
  runs. There is no length limit beyond the reserved space (24 KB for all
  texts), but very long texts may not fit the menu box.
  Texts a save state brings from another translation stay in memory behind the
  new ones, because the game may still point to them.
- **`[exe]`** — messages stored in the executable itself (pause, warnings).
  The executable's copy **in memory** is changed in place; the translation must
  fit the space of the original. A longer translation is not used (the
  original message stays) and a warning is logged.
- Codes such as `[+11]`, `[-02]` and `\x13` control width/colour: keep them.
  Accepted escapes: `\xNN`, `\n`, `\\`.
- What each number and each message is for, and the codes, are listed in
  [TEXTS.md](TEXTS.md). Leave 2105 to 2115 alone: they are the game's fixed
  passwords.

### Creating the full template

```sh
nrtool export-text "NASCAR Rumble (USA).cue" text.txt
```

This writes, from **your** copy, every menu text and executable message, ready
to translate. That file contains original game texts: use it locally. **A
translation of the whole game is for yourself, too**: publishing it needs the
permission of the owners of the game
([LEGAL.md](LEGAL.md#translations-of-the-game)). What ships with the engine,
`mods/Language/example-pt-BR/text.txt`, is a sample of eight labels.

**Accents.** With `accents = keep` the letters are written as they are, but the
fonts of the game lack most of them: a mod that wants them has to replace
`CW/FEND/FE.TRK` (menus) and `GLBLDATA.PSX` (race) under `files/` with copies whose
fonts were extended ([TEXTURES.md](TEXTURES.md#fonts-cfnt)). Those copies hold the
game's data and stay on your computer.

## `files/` — file replacement

Any file in `<mod>/files/` replaces, for the game, the file with the same path
on the disc (case-insensitive), for example `files/CW/HELPSCRN/HELP1.LSC`. Use
it for screens with drawn text (help pictures) that you made yourself.

How it works: the engine's virtual CD layer serves the new content. If the new
file is larger than the original it gets virtual sectors after the end of the
disc and the directory record is corrected when the game reads it. The image
file is never written.

Restrictions: the executable (`SLUS_010.68`) and `SYSTEM.CNF` cannot be
replaced; files that do not exist on the disc are ignored with a warning.

## Comparing a mod with the reference run

Run the [single-player check](TESTS.md#race-regression-procedure) with
the original content first. Record modded runs separately. A replacement
screen can change the VRAM checksum even when the native routines behave
correctly.

## Other mods

Other folders of `mods/` (`mods/<category>/<name>`) are turned on in the
launcher (**Advanced** tab: the first three found get a switch) or with
`mods.load` in `nrengine.ini` (or `--mod` for `nrengine_headless`), comma
separated:

```ini
[mods]
load = Packs/hd-cars, Cheats/endless-race
```

Each may hold `text.txt`, `files/`, an asset pack (`textures/`, `sounds/`,
`audio/`) and `cheats.txt`. The structure of the game's texture pages and
tracks is in [FORMATS.md](FORMATS.md), the vehicles and their resources in
[VEHICLES.md](VEHICLES.md); `nrtool cpag`, `ctrk` and `cars` read them from
your disc.

## Asset packs

An asset pack replaces what the game hands to the console hardware, without
touching the disc image: a texture when the GPU draws with it, a sound when
the SPU plays it, an audio stream when the game reads it from the CD.

```
mods/Packs/my-pack/
  textures/<index>_<clut>.png    a texture with one palette
  textures/<index>.png           a texture with any palette
  sounds/<hash>.wav              a sound effect (SPU sample)
  audio/<FILE.AV>/<stream>.wav   a stream of an .AV file (music or speech)
  models/<id>.obj                a car or an object on the road
```

**Making one.** Run the game once with a dump folder (`mods.dump_assets =
<folder>` in `nrengine.ini`, or `--dump-assets <folder>`): every texture and
sound the game uses is written there, already named as a pack expects
(`textures/*.png`, `sounds/*.wav`). Edit or redraw the files you want and copy
them to the pack. Streams are listed by `nrtool swvr <disc> CW/LOCxx/xx.AV`
(the name before `.stream`) and decoded by `nrtool swvr-wav`.

**Textures.** A texture is identified by the whole picture the game uploaded
to VRAM (a page of up to 256×256 texels) and by its palette, so one page used
with several palettes gives several files; `<index>.png` covers all of them.
The PNG (8-bit, not interlaced, up to 1024×1024) may be larger than the
original: higher resolutions are drawn with bilinear filtering on the GPU
renderers. Alpha: 0 = transparent, 255 = opaque, any other value =
semi-transparent texel (the console's STP bit), as in the dumped files.
Pictures the game draws itself (render targets) are never replaced. Texture
packs work on every renderer (the software renderer samples the nearest
texel). Replacements are packed into a 4096×4096 atlas; when it is full the
rest are skipped with a warning.

**Sound effects.** A sample is identified by its SPU-ADPCM data. The WAV (PCM
8 or 16-bit, mono or stereo, any rate) plays instead of the original for the
same time, following the pitch and envelope the game sets, so a replacement
should be as long as the original. Only the sound changes: the console's
voice still runs the original sample.

**Music and speech.** `audio/<FILE.AV>/<stream>.wav` is re-encoded into the
same places of the `.AV` file when the mod loads, and the virtual CD serves
the new file. Music streams play at 14,262 Hz (SPU pitch 052Ch, measured on
this engine): the song is resampled to that rate and cut or padded with
silence to the original length. Mono clips (speech) are stretched to the
original length. OGG is not read: convert to WAV. Which clip is said when, its
name and its length are in [SPEECH.md](SPEECH.md).

**Models.** `<id>` is the CRC32 of the shape of the game's model, 8 hexadecimal
digits; the dump folder shows them (`models/<id>.obj` with its `.mtl` and
pictures). One file replaces every car with that shape, near and far. The
file is a Wavefront OBJ in metres, y up, the front towards +z, faces
anticlockwise, up to 40,000 triangles; `vn` and `vt` are optional. Materials:
`usemtl t0`, `t1`... are the pictures the game puts on its own model, so
every car keeps its paint (their coordinates are relative to the car's own
part of the picture, as in the dumped file; which vehicles share a shape is in
[VEHICLES.md](VEHICLES.md#resources-on-the-disc-e)); any other name is a PNG of the
pack, `models/<name>.png` (up to 1024×1024, not repeated). Drawn by the GPU
renderers; `scene.depth_buffer` turns on by itself. The game's collisions
keep its own shape.

**Rules.** Packs are your own work. Dumped textures, sounds and models come from your
disc: keep them for yourself and never distribute them (see
[LEGAL.md](LEGAL.md)). Credit: the idea of replacing assets by a hash of what
the game hands to the hardware comes from the
[RecompOne](https://github.com/BlackLabelHQ/RecompOne) project; this is this
engine's own implementation (no code was copied).

## Cheats

`mods/<category>/<name>/cheats.txt`, one code per line, applied once per
frame:

```
# GameShark-style codes: TTAAAAAA VVVV (hexadecimal)
#   80  write 16-bit VVVV at 80AAAAAA     30  write 8-bit VV (00VV)
#   D0  next code only if the 16-bit value is VVVV   D1  ... is not VVVV
#   E0  next code only if the 8-bit value is VV      E1  ... is not VV
# Bad Lands and Mardi Gras open (docs/TROPHIES.md)
300B7136 0002
# named values of the RAM map (docs/RAM_MAP.md)
p1_lap = 3
```

The names follow the player wherever the game keeps its record; a code with an
address does not, and the records of the racers move from race to race
([RAM_MAP.md](RAM_MAP.md), correction of 2026-12-31). Addresses for codes of
your own: [RAM_MAP.md](RAM_MAP.md), [TROPHIES.md](TROPHIES.md#progress-v) (cups
and vehicles opened) and [SAVES.md](SAVES.md).

Cheats change what the game computes (a "modded run"): the engine says so in
the log, and results of such runs are not comparable with the reference.

## What is never done

- no byte of your `.bin`/`.iso` image is modified;
- no original text or file ships with the engine;
- mods only change what the game reads **while it runs**;
- replacing the same file twice uses the last replacement for both its data
  and its directory entry.

The asset packs, cheat names and unsafe paths are covered by `nr_asset_tests`,
`nr_geometry_tests` (OBJ models) and `nr_mod_security` ([TESTS.md](TESTS.md));
last run on 2026-12-30 with GCC, MSVC and AddressSanitizer, without a failure.
