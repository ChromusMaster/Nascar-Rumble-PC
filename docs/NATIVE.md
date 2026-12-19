# Progressive native reimplementation

## Principle

The game first runs with its own code (read from the user's image). Each
original function is then rewritten in C and **replaces** the original only
after it has been verified against it. The reimplementation therefore never
goes through a phase where "almost everything works".

## Mechanism (`src/psx/overrides.c`)

- `psx_override_add(p, address, function, name, observe_only)` registers a C
  function for an address of the executable.
- When the CPU reaches the address (outside a delay slot), the C function gets
  the whole machine, reads arguments from `a0..a3`/stack, writes results to
  RAM and `v0`, reports its modelled execution time and returns like `jr ra`.
- The modelled time is not added in one block: it is **consumed as stall
  cycles** at the return address, and interrupts (CD sectors, timers, VBlank)
  keep being serviced during it, as if the original code were running. Before
  0.3.0 the time was added at once, which delayed CD interrupts by up to
  600 000 cycles and made the intro video play slowly.
- A native function may **decline** a call (return `false`); the original
  code then runs — used for cases not covered yet.
- **Observers** only look at or adjust state and let the original
  instruction execute (e.g. capturing the active VLC table, or the steady
  physics step).

## Safety against different executables

`src/native/native.c` (and `src/native/pace.c`) keep, for every routine, the
instruction words expected at the address. If they do not match (another
executable, another region, a modified version) the routine is **not
enabled** and the original runs. The disc identification also requires the
reference SHA-1 of the executable unless the user passes `--allow-modified`.

Native state that lives outside the emulated machine (the captured BS
table, the steady-step flag) is reset when a save state is loaded, so a
snapshot from another session falls back to the original code until the game
sets it up again.

## Verification (`--verify-natives`)

On every call:

1. save the CPU state;
2. run the **original routine** nested until it returns, measuring cycles and
   recording RAM/scratchpad;
3. restore the state and run the **native version**;
4. compare all of RAM (2 MB), scratchpad and result registers;
5. keep the **original** result (a defect in the native version never changes
   the game in this mode) and log any mismatch with address and size.

On exit it prints calls, declines, checks and the ratio between the modelled
time and the measured time of the original.

## Replaced routines

| Address | Original routine | Status |
|---|---|---|
| `80098F28` | VLC table initialisation (builds lookup tables from 0xE0 MDEC values; `0` selects the standard table at `800AC290`) | **observer**: captures the active table; the original keeps running |
| `8009905C` | EA's BS decoder (bitstream → MDEC RLE), used by the `.WVE` videos, `.LSC` screens and other MDEC pictures | **replaced** by `nr_bs_decode_game` (`src/formats/bs.c`) |
| `800269E0`, `80026CF8` | game frame timing (wait for the next tick, final averaged step) | **observers** of the steady physics step, see [CONFIG.md](CONFIG.md) |

Original behaviour reproduced by the native version (including quirks): it
writes the two header half-words first; DC is `(qscale << 10) | dc` without a
mask; the escape code `0x1FF` ends the frame in any block; it finishes with
64 × `FE00`; it returns `v0 = 0`.

### Verification result (0.3.0)

Run with the reference image from boot through the logos and the whole intro
video (3 400 frames), `--verify-natives`:

```
DecodeBS (MDEC decoder) @ 8009905C calls=498 declined=0 verified_ok=498 mismatched=0
    measured cycles: original=299415239 native model=282190579 (0.942)
```

- **498 of 498 calls identical** byte for byte in RAM and registers.
- With the 0.3.0 CPU timing (memory-access costs and instruction cache) the
  original routine became about 6 % slower than before, so the time model was
  recalibrated from `200 + 31 ×` to `200 + 33 × half-words produced` cycles
  (aggregate error +0.3 % on the run above). Individual calls vary (the real
  cost depends on the bitstream content), so the decoding pace is not
  cycle-identical — a documented difference in [STATUS.md](STATUS.md).
- With the native routine the intro video plays at 14.8 decoded frames per
  second (median 4.0 fields between frames; the stream is 15 fps).

### Verification result (race, 2026-12-18)

Run at `dc12d5a` with `--verify-natives`, the original physics step and the
single-player race script for 5 600 frames. A temporary local print, not
kept in the code, logged each call:

- **551 of 551 calls identical** in RAM, scratchpad and `v0`.
- Aggregate time: original 325 202 412 cycles, model 325 949 527 (1.002).
- Per call, model/original: minimum 0.923, median 1.004, maximum 1.161.
  Mean absolute error 4 397 cycles; largest 73 653 cycles, about 13 % of
  a 60 Hz field.
- A least-squares fit on the output size (`−5 972 + 33.27 ×` half-words)
  leaves the same error (mean 4 109 cycles). The cost follows the
  bitstream content, so no linear model on the output size removes it.

These per-call shifts move CD, timer and VBlank interrupts relative to the
game. This explains why the run without overrides ends with `B44C90EC`
instead of the golden `50A0F62F`
([BS decoder timing audit](FORMATS.md#bs-decoder-timing-audit)). Matching
it would need a cycle-exact decoder cost, including the instruction cache
state after the call. Neither run is a hardware capture.

The data test (`nrtests` with `NR_DISC`) repeats the verification over the
first 1 500 frames and fails on any mismatch.

## Headless race trials

The table above covers the standard engine. On the reference executable,
`--profile-race` enables additional C99 paths. Outside the profiler,
`--native-trials` or `engine.native_trials = 1` enables the same paths in
normal play (alpha), and a build configured with `NR_NATIVE_TEST_BUILD=ON`
always enables them. They are timed for the console CPU speed: with
`engine.cpu_overclock = 4` they declined 97.8% of calls, against 9.5% at
x1. The test build therefore fixes the CPU at x1, the original fps and GPU
timing. The measured run registered
273 entries including an observer. A single routine may have several
entries. A successful partial path can resume inside the original function.

| Mode | What happens at an uncovered instruction |
| --- | --- |
| Ordinary race profile | The interpreter executes it. |
| Private AOT race profile | A locally generated block executes it. Missing or changed code stops the run. |
| `--strict-manual` | Execution stops before either backend runs. Exit 3 reports the frame, PC, link register and reason. |

The manual check first stopped at frame 1, PC `800A5440`, with link
register `80001CA0`. A live link register alone cannot prove the caller.
For the next conversion, check both the entry and the continuation, then
compare the paired traces as described in [FORMATS.md](FORMATS.md).

The controller wait now yields at device deadlines. The measured
`PadWait` path declined zero of 148,224 attempts. CD and serial helpers
also check the cycles available inside interrupted calls. A short window
must leave the outer stall available to resume unchanged.

## Adding a routine

1. Locate and understand the function (`nrtool disasm`, `--watch-pc`,
   `--trace`, `--profile-pc`).
2. Implement it in C in `src/native/` (or as a decoder in `src/formats/`).
3. Add the entry to `k_natives` with its signature words.
4. Run `--verify-natives` through every part of the game that calls the
   routine; require zero mismatches.
5. Calibrate the cycle cost with the printed ratio.
6. Update this table and `docs/STATUS.md`.
