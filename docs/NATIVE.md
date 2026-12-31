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
- The modelled time is normally **consumed as stall cycles** at the return
  address, and interrupts (CD sectors, timers, VBlank) keep being serviced
  during it, as if the original code were running. Before 0.3.0 the time was
  added at once, which delayed CD interrupts by up to 600 000 cycles and made
  the intro video play slowly. Bounded routines that end on the instruction
  crossing their bound, polls that model that instruction, and calls made
  inside an interrupt handler while an interrupted routine owns the stall
  are charged at once instead (see [Event horizon](#event-horizon-2026-12-21)).
- A native function may **decline** a call (return `false`); the original
  code then runs — used for cases not covered yet.
- **Observers** only look at or adjust state and let the original
  instruction execute (e.g. capturing the active VLC table, the steady
  physics step, or the widescreen view tests).

## Safety against different executables

`src/native/native.c` (and `src/native/pace.c`, `src/native/widescreen.c`,
`src/native/step_ranges.c`) keep, for every routine, the CRC32 of a range of
the code expected at the address (`psx_code_matches`); no instruction word
is kept. If it does not match (another executable, another region, a
modified version)
the routine is **not enabled** and the original runs. The disc
identification also requires the reference SHA-1 of the executable unless
the user passes `--allow-modified`.

Native state that lives outside the emulated machine (the captured BS
table, the steady-step flag) is reset when a save state is loaded, so a
snapshot from another session falls back to the original code until the game
sets it up again.

## Verification (`--verify-natives`)

On every call:

1. save the machine: CPU, RAM, scratchpad, devices (CD-ROM, timers, pads,
   serial port, DMA, interrupts), the kernel state and the clock;
2. run the **native version** and note where it stops: the return address,
   or the address inside the original where it resumes (a loop head after a
   bounded batch, the rest of the routine);
3. restore the machine and run the **original** nested, with interrupts
   held off (they are serviced right after), up to that point with the same
   stack pointer. A routine that resumes inside a loop passes that point once
   per iteration: the original stops at the first pass where the registers
   live there match the native's, or at the first pass after the native's
   modelled time;
4. compare all of RAM (2 MB), scratchpad and the result: `v0` for a routine
   that returns; for one that resumes, the registers the original reads from
   there on before writing them (a liveness pass over the code from that
   point, then the machine runs on, one instruction at a time, to see which
   of the differing registers are really read, and goes back);
5. keep the **original** result (a defect in the native version never changes
   the game in this mode) and log any mismatch with address and size.

A native that declines leaves the machine untouched and the original runs as
usual. If the original does not reach the native's end point within the
native's time × 8 plus one frame, the mismatch is logged and the machine goes
back to the call, where the original runs as usual. Routines that wait on an
interrupt or a device (a flag set by the VSync handler, the GPU or CD-ROM
status) are not verified: run nested with interrupts held off, they would
spin while the drive kept reading.

Until 2026-12-22 the original ran first, as a call that ended when it
returned; the trial routines that start or resume in the middle of a
function never returned there, so the whole game ran nested with interrupts
held off until the CD-ROM read past the end of the disc.

On exit it prints calls, declines, checks and the ratio between the modelled
time and the measured time of the original.

## Replaced routines

| Address | Original routine | Status |
|---|---|---|
| `80098F28` | VLC table initialisation (builds lookup tables from 0xE0 MDEC values; `0` selects the standard table at `800AC290`) | **observer**: captures the active table; the original keeps running |
| `8009905C` | EA's BS decoder (bitstream → MDEC RLE), used by the `.WVE` videos, `.LSC` screens and other MDEC pictures | **replaced** by `nr_bs_decode_game` (`src/formats/bs.c`) |
| `800269E0`, `80026CF8` | game frame timing (wait for the next tick, final averaged step) | **observers** of the steady physics step, see [CONFIG.md](CONFIG.md) |
| `80057614`, `80057CA0`, `80057CBC`, `80058DC0`, `80058E4C` | the loop over the parts of the cars' step | **observers** of `engine.physics_parts`, only when it is on ([below](#the-cars-2026-12-28)) |
| `8005C8F4` | end of the contact between two cars, before the narrator is told | **observer** of `game.lost_lines`, only when it is on ([SPEECH.md](SPEECH.md#events)) |
| `80016B54` | camera setup, after the lens values are copied to `800AFA30` | **observer** (widescreen only): widens the horizontal view tests, see [GRAPHICS.md](GRAPHICS.md#validation-status) |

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

Run at `bae2aa6` with `--verify-natives`, the original physics step and the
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
game. This explained why the run without overrides ended with `B44C90EC`
instead of the golden `50A0F62F` (until the exact event dispatch of
2026-12-21; both runs now end on `6FA475B2`)
([BS decoder timing audit](FORMATS.md#bs-decoder-timing-audit)). Matching
it would need a cycle-exact decoder cost, including the instruction cache
state after the call. Neither run is a hardware capture.

The data test (`nrtests` with `NR_DISC`) repeats the verification over the
first 1 500 frames and fails on any mismatch. Last run: 2026-12-30, no
mismatch; the instruction-level models matched the interpreter on all
covered instructions, and the three race scripts ran with 0 refused calls and
the same instruction counts as in the
[checkpoint](STATUS.md#model-only-routines-2026-12-22-merged-as-21aac88).

## Headless race trials

The table above covers the standard engine. On the reference executable,
`--profile-race` enables additional C99 paths. Outside the profiler,
`--native-trials` or `engine.native_trials = 1` enables the same paths in
normal play (alpha), and a build configured with `NR_NATIVE_TEST_BUILD=ON`
always enables them. They are timed for the console CPU speed: with
`engine.cpu_overclock = 4` they declined 97.8% of calls, against 9.5% at
x1 before the [event horizon](#event-horizon-2026-12-21) (1.22% after it,
0 with the [instruction-level models](#instruction-level-models-passo-2026-12-21)).
The test build therefore fixes the CPU at x1, the original fps and GPU
timing. Since 2026-12-22 the trials register 127 entries (the removed
`race.c` and `geometry_paths.c` registered 144 more; their routines now run
through the instruction-level models). A single routine may have several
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

The controller, CD and serial helpers of `race.c` skipped their wait loops
to the next device deadline. Since 2026-12-22 they run through the
instruction-level models, which execute those loops instruction by
instruction: identical frames, about 8 % more time with `--native-trials`.

## Event horizon (2026-12-21)

Most refused calls were not missing cases: a routine declined whenever any
scheduler event (a scanline, an SPU batch) fell inside its modelled time,
because its outputs are committed before the event is dispatched. Two
changes remove that limit without changing any result.

1. **Exact event dispatch** (`cpu_run`). An event scheduled by the code
   during a slice now ends the slice as well, so every event is dispatched
   right after the instruction that reaches it. Before, such an event waited
   for the end of the slice (up to 2 048 cycles), and the lateness depended
   on how earlier work had been sliced. Native stalls changed that slicing,
   so any native routine running across an event changed the game. This
   timing change alters the golden checksums (`race5600` `50A0F62F` ->
   `6FA475B2`, `race2p_early5600` `9A4F5F9C` -> `EB4EC43C`,
   `race2p_late5600` `18A8AAB2` -> `B35925F2`; `boot400` unchanged).
2. **Horizon** (`psx_native_horizon`). A routine that touches only RAM,
   scratchpad and the GTE may run across an event when dispatching it later
   changes nothing observable: no accepted interrupt, and nothing scheduled
   from the dispatch cycle. Line events, SPU batches, timer events without
   an accepted interrupt, DMA completions and SIO acknowledgements qualify;
   CD-ROM events always bound the routine. A routine that reads device state
   also stops at the events that change it (`psx_override.watch`): DMA for
   `DiscTransfer`, SIO for the controller paths, every event for
   `VideoTimer`.

Smaller changes (the `race.c` ones are history: that file was removed on
2026-12-22): a load still in its delay slot completes before the native
routine when the routine's first instruction does not use its register;
`SpritePacket` accepts a stack frame in the scratchpad; `TerrainSides` checks
the actual SUB overflow instead of a coordinate range; `ShadeTriples`
accepts the counts that still run one triple; `PollStatus` covers the idle
wait of state 1; `WaitForCounter` models the load that crosses the event.

Validation, same scripts as the golden values (5 600 frames each):

| Script | Stock instructions | Trial instructions | Calls | Refused | Rate | Stock = trial |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| Single player | 1,388,687,332 | 173,260,906 | 7,447,141 | 91,161 | 1.22% | `6FA475B2` |
| Two players, earlier start | 1,383,200,750 | 177,042,226 | 7,799,948 | 94,563 | 1.21% | `EB4EC43C` |
| Two players, later start | 1,382,487,033 | 174,540,979 | 7,689,214 | 92,240 | 1.20% | `B35925F2` |

With every override disabled (`--no-native`) the single-player run now ends
on the same `6FA475B2` (1,616,109,915 instructions): with events dispatched
right after the instruction that reaches them, the BS decoder's per-call
time model no longer changes the final frame of this script.

A one-lap race to the results screen (14 460 frames) gave identical frames
and RAM at six points with and without the trials: 902,612,660 instead of
3,897,377,486 interpreted instructions (76.8% fewer) and 1.06% refused
calls (9.79% before).

### What the horizon could not close

The refusals left after the horizon sat at events that a routine-level call
cannot cross exactly: an accepted interrupt (the original takes it in the
middle of the routine), a CD-ROM event (it schedules its follow-up from the
dispatch cycle), polls that wait for exactly that event, and a few data
shapes not modelled. All of them need the machine state at any instruction
of a routine. The instruction-level models below provide it.

## Instruction-level models ("Passo", 2026-12-21)

`src/native/step.h` describes each kind of MIPS instruction as a small C
function with the interpreter's exact semantics and timing: load and branch
delay slots, instruction cache, load, multiply/divide and GTE costs, COP0
moves. `src/native/step_ranges.c` lists the code they cover, the native race
routines and the functions they call: 53,975 instructions in 174 ranges
(18,753 in 129 until the cars came in on 2026-12-28), as addresses and CRC32 values only. The repository holds no game code: at
registration `step.c` checks each range against its CRC32 and decodes the
instructions already loaded from the user's disc into a table of those C
functions.

When a routine-level native declines, `psx_override_try` hands the call to
`nr_step_run`, which runs the original instructions in C one at a time. It
stops where the CPU loop must act (an interrupt, an event, a stall, the
entry point of another native routine, a watched PC) and resumes at the next
covered instruction. SYSCALL and BREAK, which always raise exceptions, are
left to the interpreter. A covered word that changes after registration
(a mod or a cheat) is decoded again before it runs, so patched code runs
with its new meaning; a word the models cannot run goes back to the
interpreter. Stepped instructions are not counted as
interpreted instructions; `stepped=` in the override report counts the
calls that needed them.

Every case is compared with the interpreter by `nr_step_check RAM.bin`
(random registers, delay slots, pending loads, warm and cold instruction
cache) and by the game data test, which also rewrites a covered word.
`scripts/gen_steps.py` recomputes the covered ranges from a RAM image of the
user's game after a change to the native routines.

Results, same scripts as the golden values:

| Script | Trial instructions | Refused | Frame 5,600 |
| --- | ---: | ---: | --- |
| Single player | 145,648,291 | **0** | `6FA475B2` (stock: same) |
| Two players, earlier start | 148,277,699 | **0** | `EB4EC43C` (stock: same) |
| Two players, later start | 145,657,319 | **0** | `B35925F2` (stock: same) |

Over the one-lap race to the results (14,460 frames), frames and RAM stay
identical at six points: 817,035,585 interpreted instructions instead of
3,897,377,486 (79.0% fewer), 0 refused calls, 344,770 calls continued by
the models.

Limit: the models require the CPU at x1 (no overclock).

### Model-only routines (2026-12-22)

Some routines have no routine-level native code at all: ObjectVisibility,
ObjectDispatch, ObjectEffects, SubdivideFace and SectorFaces (formerly
`geometry_paths.c`) and the 23 race paths (formerly `race.c`: terrain edges
and sides, CD-ROM command and status, pad and serial I/O, text lookup,
sprite packets, dithering, disc transfer). Both files were register-level
translations of game code and were removed. `MODEL_ONLY` in
`scripts/gen_steps.py` keeps their address ranges so that `step_ranges.c`
still covers them; the models run them with the interpreter's exact
semantics and timing. Frames are byte-identical; see the
[checkpoint](STATUS.md#model-only-routines-2026-12-22-merged-as-21aac88).

### The cars (2026-12-28)

`80030CAC` updates all the racing cars once per game frame. What it does was
read in the running program, to know where the handling comes from (the rows
on the computer's cars and on tyres only in outline):

| Step | Where | What it does |
|---|---|---|
| Race | `8002FC9C`, `8002EC00` | the order of the cars, the prizes they use |
| Computer's cars | `80030928`, `8002DE7C`, `8002F4AC` | the next point of the path, where to aim with other cars near, and from that steering and throttle |
| Parts | `80056C6C` | the step of the frame, cut in two halves from 16 ticks (1/300 s) on; for each part: |
| Speed | `80054A14` | keeps the speed below its limit and moves the car by it |
| Rotation | `8004CDB4` | turns the car's axes around the axis of its spin and makes them square again |
| Ground | `80065230`, `80064ACC` | the face of the track under each wheel, its height, slope and surface |
| Height limit | `80055F44` | no higher above the ground than the face allows ([FORMATS.md](FORMATS.md#in-memory-the-track-and-the-models-v)) |
| Bodies (last part only) | `80055010`, `8004F650`, `8004FDD4`, `80055748` | corners of the body; its sides against the walls; its corners against the ground and the other cars; whether the middle of the car crossed a wall on the way |
| Springs | `80056C6C` | four springs with dampers, and the lowest one keeps the car out of the ground |
| Push (last part only) | `80050210` | what a contact does to speed and spin |
| Tyres | `80052DBC`, `800524B4` | load of the springs, grip of each surface and slip change speed and spin; the second one for a car in the air |

**Without the interpreter.** `MODEL_ONLY` in `scripts/gen_steps.py` holds the
entry `80030CAC` and what the two kinds of car answer to the game's messages
(`80030F84`, `80060190`, `8002C894`); everything they call comes with them,
35,222 instructions more. They run with the interpreter's exact semantics and
timing, checked one by one by `nr_step_check` (53,975 instructions, no
mismatch) and by whole races: the same pictures with a quarter fewer
interpreted instructions ([checkpoint](STATUS.md#native-race-checkpoint)). In
the scripted race the interpreter still gets 11 instructions of the covered
code; the cars alone were 33 million before.

They were **not written again in C**: most of this code is the tuning of the
game, which cannot be written "from what it does" without copying it
([LEGAL.md](LEGAL.md)).

**Shorter parts** (`src/native/parts.c`, `engine.physics_parts = fine`). The
loop of `80056C6C` already handles parts; five observers have it make more of
them (at most 5 ticks) and look at the bodies in every one, with the ticks of
that part. The game's own code does all the work. Checks:

| Check | Result |
|---|---|
| Every step from 1 to 25 ticks, whole or in the game's halves, for every length from 2 to 15 | handed out whole, no part too long or left with one tick (unit test `physics parts`) |
| Scripted race with the steady step | two parts per step, the bodies tested in both, all six cars racing (disc test `fine`) |
| Car thrown at walls, 30 ways on four tracks at 160 mph; distance from the same throw with parts of 2 ticks | after 5 steps 0.73 m (whole step 1.19 m), after 15 steps 1.43 m (2.30 m), medians |
| Straight on, five places | after 5 steps 0.33 m (0.35 m), after 15 steps 0.85 m (1.62 m), medians |
| Pace in a busy moment, processor at 1x | 2.23 fields per frame instead of 2.03; at 2x, the automatic choice with short parts, 2.00 |

The distances are against the finest parts tried, not against a console.

## Adding a routine

1. Locate and understand the function (`nrtool disasm`, `--watch-pc`,
   `--trace`, `--profile-pc`).
2. Implement it in C in `src/native/` (or as a decoder in `src/formats/`),
   written from what the routine does, never as an instruction-by-instruction
   or register-level translation ([LEGAL.md](LEGAL.md)). A routine that needs
   no native code can run through the instruction-level models instead: add
   its range to `MODEL_ONLY` in `scripts/gen_steps.py`.
3. Add the entry to `k_natives` with the CRC32 of its first 32 bytes
   (`psx_code_matches`).
4. Run `--verify-natives` through every part of the game that calls the
   routine; require zero mismatches.
5. Calibrate the cycle cost with the printed ratio.
6. Update this table and `docs/STATUS.md`.
