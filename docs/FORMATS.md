# NASCAR Rumble file formats (SLUS-01068)

Descriptions obtained by reverse engineering the user's copy and, where
noted, validated against what the original program produces at run time. No
game data accompanies this document — only the structure.
Confidence: **[V]** validated against the running original; **[E]** structure
confirmed on every file of the disc; **[H]** hypothesis not yet confirmed.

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

Resource types seen: `RPNS`, `Cshd`, `Cvkh`, `Cvkb`, `Cpag`, `Ctrk`, `Ctos`,
`Cnet`, `Cdcs`, `Cobj`, `Cact`, `Cctr`, `TkFE`, `Cfnt`, `Bmdc`, `Crle`,
`Lmdc`, `Tmdc`, `Gmdc`, `McIc`, `TxtR`, `Csfx`. The meaning of each type is
**not** documented yet (pending; the game interprets them with its own code).

`nrtool ctrl IMAGE FILE` lists the blocks and resources.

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

The sample rate is **not** stored in the headers **[H]**: the game sets it
when programming the SPU (pitches seen between `0x514` and `0x5CD`).
`nrtool swvr-wav` writes 22 050 Hz by default; listening at another rate may
be needed.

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
