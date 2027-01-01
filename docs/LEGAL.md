# Legal and distribution

## What this project contains

Only source code, build scripts, packaging files, tests and documentation
written for this project, under the MIT licence (`LICENSE`), plus the
third-party files listed in `THIRD_PARTY_NOTICES.md` (`stb_truetype.h`,
public domain/MIT). The icon in `packaging/linux/nrengine.svg` is original
artwork made for this project (CC0), as are the launcher and headless icons
in `packaging/icons/`. The pictures in `docs/images/` are captures of the
project's own launcher: its interface and its built-in test picture. They
contain no game content; captures of the running game are never committed.

## What this project never contains

- the game's executable (`SLUS_010.68`) or any part of its code;
- disc images (`.bin`, `.cue`, `.iso`, `.chd`, …);
- files from the disc (`.TRK`, `.LSC`, `.WVE`, `.AV`, `GLBLDATA.PSX`…) or data
  extracted from them (textures, models, sounds, videos, screenshots, texts);
- a PlayStation BIOS (the engine needs none: the kernel is reimplemented at
  high level from public documentation). No BIOS is downloaded, requested or
  loaded by any program or script, and `check_package.py` refuses `SCPH*`
  files;
- saves / memory cards, machine snapshots and the save states of the player
  (`savestates/`): they hold the game's memory;
- translations of the game's texts, beyond a sample ([below](#translations-of-the-game));
- textures, sounds, music or models dumped from the disc (`--dump-assets`) or
  packs made from them: asset packs shared with others must hold only your own
  work; CHD images of the disc are disc images too (`.chd` is in
  `.gitignore`; the only CHD in the repository is synthetic test data);
- track meshes exported from the disc (`nrtool ctrk-obj`), RAM and
  scratchpad dumps (`--ram-at`), transform and voice logs (`--gte-log`,
  `--voice-log`): they are the game's data and stay on your PC;
- what `nr_render_check` writes: the snapshots in `NR_TEST_CACHE` hold the
  game's memory, and the pictures of `--save` and `--out` show the game; the same
  for the folder of `scripts/picture_compare.py`, and for the recordings that
  `scripts/ref_compare.py` makes and deletes;
- DuckStation, or anything from it: the two scripts start the copy that you have,
  with the BIOS of your console. Its licences (CC-BY-NC-ND and PolyForm Strict)
  allow no works made from it, so its code is neither copied nor rewritten here;
- the Steam Audio SDK and `phonon.dll` (Apache-2.0, optional: a build that
  uses it takes the headers from a folder outside the repository and loads
  the library at run time);
- the AMD FidelityFX FSR 1.0 and CAS code (a build that uses it takes it from
  a folder outside the repository and embeds it, and then carries AMD's MIT
  notice, see `THIRD_PARTY_NOTICES.md`);
- the AMD FSR SDK (FSR 2/3/4) and the NVIDIA DLSS SDK, and their libraries
  `amd_fidelityfx_upscaler_dx12.dll`, `amd_fidelityfx_upscaler_vk.dll` and
  `nvngx_dlss.dll`: a build that uses
  them reads the declarations from a folder outside the repository and loads
  the library that the player got from its maker, under the maker's licence.
  The packages of NR Engine do not hold them.

This applies to the source archive, the Windows zip and the Debian package
alike. The user supplies their **own legal copy** of the game by selecting the
image in the launcher (or placing it in `gamedata/`). Files are read from that
image while the game runs; the engine writes no copy of them and **never
modifies any game asset** — every enhancement acts on the picture shown, on
timing, or on data the user supplies (mods), in memory only. Tools such as
`nrtool lsc`/`swvr-wav`/`export-text` and the diagnostic options
`--ram-at`/`--save-state-at` only write files where the user asks, for
personal use — those files must not be redistributed.

## Translations of the game

Checked on 2027-01-01, when a complete translation into Brazilian Portuguese was
made for the user. May it be part of the repository? **No.** What was looked at:

| Source | What it says |
|---|---|
| [Lei 9.610/98](https://www.planalto.gov.br/ccivil_03/leis/l9610.htm) (Brazil), art. 29, III and IV | adapting a work and translating it into any language need the prior, express permission of the author |
| the same, art. 5, VIII, g and art. 7, XI | a translation is a derived work; it is protected itself, which takes nothing from the rights in the original |
| the same, art. 8, VI | names and titles by themselves are not protected |
| the same, arts. 46 to 48 | the exceptions (quotations, small excerpts, parody, private use of them) do not cover publishing a whole translation |
| [Lei 9.609/98](https://www.planalto.gov.br/ccivil_03/leis/l9609.htm), arts. 2 and 6 | a program is protected like a literary work; none of the exceptions is a translation for others |
| [Berne Convention, art. 8](https://www.law.cornell.edu/treaties/berne/8.html) | the exclusive right to translate and to allow translations is the author's |
| [17 U.S.C. §§ 101, 106(2)](https://www.copyright.gov/title17/92chap1.html) (United States, where the game and this repository's host are) | a translation is a derivative work, and making them is reserved to the owner; fair use (§ 107) is decided case by case and is nothing to build a repository on |

A translation of everything follows the original sentence by sentence, its help
texts and hints included, and its `[exe]` part must quote the original messages
to find them. Without the permission of the owners of the game it cannot be
published, free of charge or not. Its pictures (loading screens, hints,
headings) would in addition be altered copies of the game's own.

So the repository holds the **tool** (the format of `mods/Language`, `nrtool
export-text`) and a **sample** of eight isolated labels such as "1 Jogador", and
nothing more; `scripts/check_package.py` refuses a `text.txt` with more than 20
entries and `.gitignore` leaves other languages out. Whoever makes a translation
makes it from their own disc and keeps it to themselves.

## Identification data included

To recognise the right image and protect the native routines, the code holds
only **non-expressive metadata**:

- names, sizes and CRC32 of the files on the disc
  (`src/disc/manifest_slus01068.c`);
- the SHA-1 of the executable;
- routine addresses and the CRC32 of a range of their code as a signature
  (`psx_code_matches`, used by `src/native/native.c`, `src/native/pace.c`,
  `src/native/widescreen.c`, `src/native/step_ranges.c` and
  `src/mods/mods.c`), only to check that the code in memory is the expected
  one before replacing or observing it. No instruction word of the game is
  kept;
- VRAM CRC32 values for regression (`tests/golden_slus01068.txt`).

The documents add identifiers: numbers, addresses, names of vehicles, tracks,
files and streams, sizes, and what each thing does, in our own words
([VEHICLES.md](VEHICLES.md), [TRACKS.md](TRACKS.md), [SPEECH.md](SPEECH.md),
[TROPHIES.md](TROPHIES.md), [SAVES.md](SAVES.md), [TEXTS.md](TEXTS.md), [TEXTURES.md](TEXTURES.md)). They
never quote the game's texts, passwords or spoken lines, and give no pictures,
sounds or code.

None of these values allows rebuilding game content.

## Reverse engineering

The documented formats and routines were found by observing the original
program running on the engine, from the user's copy, for interoperability, and by
reading its executable with a disassembler (Ghidra). What the disassembler
writes is a translation of the game's code: it stays on the PC where it was
made.
Native routines are written from what a routine does, never as an
instruction-by-instruction or register-level translation of its code.
Routines without native code run through the instruction-level models,
which decode the code of the user's own disc at run time. On 2026-12-22 two
files that were register-level translations (`src/native/geometry_paths.c`
and `src/native/race.c`) were removed, and the repository history was
rewritten to replace them with stubs in every commit.
The hardware tables (SPU Gaussian interpolation, GTE division, BS Huffman
codes, MDEC tables) follow public technical documentation of the PlayStation
(see `THIRD_PARTY_NOTICES.md`).

### Private profiling output

A local race map can contain executable words from the disc. Generated C
and binaries linked with those blocks carry the same restriction. Keep
them, traces and screenshots local. Share aggregate counts and checksums
as in the [status report](STATUS.md#native-race-checkpoint).

## Package check

`scripts/check_package.py` walks a folder (or a ZIP) and fails if it finds
disc image extensions, PS-X executables, file names from the game disc, binary
files or captures. The project's own images listed above are accepted only
when their SHA-256 matches the value recorded in the script, so any change to
them has to be reviewed. It is run on every source archive before delivery. The
binary packages are checked by listing their contents (only the engine's own
programs, the SDL DLL on Windows, documentation and the example language pack
with translations written for the project).

## Problem reports

Crash reports and `nrengine.log` contain the program version, the commit,
the operating system and log lines (file names, settings, engine messages).
They contain no game data. Users are told to attach them to issues and never
to attach game files, images, memory cards, save states or a BIOS.

## Rules for contributors and LLM assistants

[`memory.md`](../memory.md) records these rules for everyone who changes the
repository, including LLM assistants.

## Trademarks

NASCAR, NASCAR Rumble, EA SPORTS and PlayStation are trademarks of their
respective owners. This project is independent and is not affiliated with,
sponsored or endorsed by them.

*This document describes the project's practices and is not legal advice.*
