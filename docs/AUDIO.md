# Audio: output quality, 3D sound and ray tracing

The console mixes 24 voices into one stereo signal at 44.1 kHz. NR Engine can
play exactly that (the default), or take the SPU's voices before the mix and
process them on the PC:

- **output quality**: device rate 44.1, 48 or 96 kHz (windowed-sinc
  resampler), 5.1 / 7.1 speakers with optional upmix, a cubic interpolation
  of the samples instead of the console's Gaussian one, the level of the
  console's own reverb;
- **3D sound**: the voices the game plays for objects in the race (the cars'
  engines, skids, crashes) are placed where those objects are, around the
  camera: panning on speakers, a model of the head (HRTF) on headphones;
- **ray tracing**: rays on the track mesh muffle sounds behind walls and
  hills (occlusion), add the echoes of nearby walls (early reflections) and a
  reverb that follows the surroundings (a tunnel rings, an open stretch does
  not).

The game itself is not changed: the emulated SPU, its memory and its reverb
run as on the console (the tests' reference checksums do not change); only
what is sent to the sound card differs. The game's own loudness of each
sound (which already falls with distance) is kept: the PC adds the
direction and the acoustics. Music, speech and menu sounds have no place in
the world and are played as the console mixes them.

## Settings

Launcher → **Audio** tab, or `[audio]` in `nrengine.ini` (`--audio KEY=VALUE`
on the command line):

| Key | Values | Default | |
|---|---|---|---|
| `spatial` | `off`, `speakers`, `headphones` | `off` | 3D placement |
| `raytracing` | `off`, `occlusion`, `full` | `off` | `full` = occlusion, echoes and reverb |
| `engine` | `own`, `steam` | `own` | NR Engine's own processing or Valve's Steam Audio |
| `output_rate` | `44100`, `48000`, `96000` | `44100` | |
| `channels` | `stereo`, `5.1`, `7.1` | `stereo` | speakers; headphones are always stereo |
| `upmix` | `0`, `1` | `0` | 5.1/7.1: music and voices also to centre, surrounds and LFE |
| `interpolation` | `gaussian`, `cubic` | `gaussian` | how samples are read between their points |
| `game_reverb` | 0–200 (%) | 100 | the console's reverb |
| `reverb` | 0–200 (%) | 100 | the ray-traced reverb |
| `thread` | `0`, `1` | `1` | process on a thread of its own (off the emulation's core) |

With every key at its default the console's stereo output is played as
before.

## How it works

1. **Voices apart.** For every output sample the SPU (`src/psx/spu.c`) also
   writes an output frame: the voices placed in the world one by one (mono,
   at the power of the game's left and right volumes) and everything else
   mixed in stereo (the "bed": other voices, CD audio, a share of the
   console's reverb).
2. **Where each sound is.** Once per frame `src/app/gamestate.c` reads the
   game's own sound records: which voice plays for which object, the cars'
   positions and the camera (position and orientation). The addresses are in
   [RAM_MAP.md](RAM_MAP.md).
3. **Track geometry.** The game keeps the name of the `.TRK` file of the race
   (`800AB7A0`); its mesh (`TSEG`,
   [FORMATS.md](FORMATS.md)) is decoded and a bounding volume hierarchy is
   built for the rays (`src/audio/rtscene.c`): about 30,000 triangles per
   track. Each triangle gets a material from the texture the game puts on it
   (`TTEX`, [FORMATS.md](FORMATS.md)): the mean colour of its texture
   region says hard (grey or dark: asphalt, concrete, rock; also red and
   purple), soil (brown, ochre, sand), vegetation (green) or water (blue),
   and an earth-coloured face steeper than 45° counts as rock (canyon
   walls). On Gold Rush 1: 17,500 hard, 6,609 soil, 1,067 vegetation and
   2,608 water triangles (a light blue surface above the road on the west
   side is taken as water). This is a guess from colours, not data from the
   game. Absorption (low, mid, high frequencies): hard 0.02/0.03/0.05, soil
   0.15/0.30/0.45, vegetation 0.15/0.35/0.60, water 0.01/0.01/0.02,
   unknown 0.10/0.20/0.30.
4. **Processing** (`src/audio/spatial.c`, blocks of 512 samples):
   - direction: constant-power panning (stereo), pairwise panning between
     neighbouring speakers (5.1/7.1); on headphones the interaural time
     difference (Woodworth's formula, head radius 8.75 cm) and a head-shadow
     filter per ear (Brown and Duda's one-pole/one-zero model), plus a
     softer top end for sounds behind;
   - occlusion: 6 rays from the listener to points around each source; the
     share that is blocked lowers the level (down to 30 %) and the top end
     (down to 700 Hz);
   - early reflections: 12 rays leave each source; a hit whose point sees
     the listener becomes an echo with the path's delay, its direction, a
     softer top end and the level the surface keeps (1 − its mid-frequency
     absorption, in energy) (up to 4 per voice, faded in and out);
   - reverb: 16 rays from the listener measure how enclosed it is, the
     mean free path and the mean absorption of the surfaces hit; Sabine's
     formula gives the reverb time and level of an 8-line feedback delay
     network.
   The rays run on the processor; no graphics card is involved (measured
   cost below).
5. **Output**: resampled to the device rate; the same resampler follows
   the drift between the emulated and the device clocks (at most ±0.5 %).
6. **Its own thread.** After each emulated frame the emulation thread only
   reads the game's state and hands the frame's samples and the scene to the
   audio thread (a queue of 16 frames); the rays, the placement and the
   resampling run there, about one frame behind, and the window takes what
   it has finished. The output is the same byte for byte as on one thread
   (own engine). `thread = 0` processes on the emulation thread instead.

## Split screen

In a two-player race the game plays every sound of the race twice, once for
each player: player 1's on the left speaker and player 2's on the right one,
each as loud as its distance to that player's camera makes it. The 3D sound
keeps that arrangement and adds the directions: each of the two voices is
placed around **its own player's camera**, inside that player's half of the
room.

- Player 1 has the left half. What is to their left sounds at the left edge,
  what is ahead in the middle of the half, what is to their right at the
  centre of the room. Player 2 has the right half, the same way round.
- With 5.1 / 7.1 a sound ahead uses the front pair, one beside the side pair
  and one behind the back pair, always inside the half.
- Occlusion and echoes are traced from the camera of the player who hears the
  sound. Both share one reverb, whose time lies between those of their
  surroundings; each voice sends to it what its own player's surroundings
  give back.
- Steam Audio simulates for one listener, so a second simulator is started for
  player 2 when a split screen begins (56 ms, on the audio thread).

Until 2026-12-28 both voices were placed around player 1's camera.

## Steam Audio

`engine = steam` uses Valve's Steam Audio (Apache-2.0) for the placed
voices: its HRTF or panning, its occlusion and air absorption on the track
mesh (with the same materials; vegetation also scatters more and lets more
through) and, with `raytracing = full`, a listener-centred reflection simulation
convolved with the placed voices (every fourth frame, 2,048 rays, 4
bounces). The SDK is not part of this repository: build with
`-DNR_STEAMAUDIO=ON -DNR_STEAMAUDIO_SDK_DIR=<steamaudio folder>`
([BUILD.md](BUILD.md#steam-audio)) and put `phonon.dll` (Windows) or
`libphonon.so` (Linux) next to the programs. Without them the engine says
so in the log and uses its own processing.

## Measured HRTFs (open for forks)

The own engine models the head with formulas (Woodworth's time difference,
Brown and Duda's head shadow). It needs no data and runs everywhere, but it
is generic: elevation and front/back cues are weak. Steam Audio uses a
measured HRTF (its default set) and can load another one from a SOFA file
(`IPL_HRTFTYPE_SOFA`). A measured HRTF in the own engine was set aside on
2026-12-22: at this stage of the project it does not pay off. **Anyone who
forks the project and wants to work on it is welcome to**; what it takes is
written here.

**Measuring one** (a personal HRTF) is laboratory work:

- an anechoic or very dry room;
- small microphones at the entrance of both ear canals (or a dummy head);
- a loudspeaker moved to hundreds of directions around the head (an arc and
  a turntable), playing exponential sine sweeps;
- an audio interface with known latency;
- processing: deconvolution of the sweeps into impulse responses, time
  windowing (to remove room reflections), diffuse-field equalisation,
  headphone compensation, and storage in the AES69 "SOFA" format.

**Without a laboratory:**

- public measured sets: MIT KEMAR (a dummy head), CIPIC (UC Davis, dozens of
  subjects), ARI (Acoustics Research Institute, Vienna), SADIE II (University
  of York), LISTEN (IRCAM). Each has its own licence and attribution terms:
  read them before shipping any file with the engine, and keep the files
  outside the repository if the licence does not allow redistribution;
- a numerically simulated HRTF from a 3D scan of the head and ears (for
  example the open-source Mesh2HRTF project).

**What the own engine would need:**

1. A SOFA reader. SOFA files are netCDF-4/HDF5: either a library (a new
   dependency, to be listed in `THIRD_PARTY_NOTICES.md`) or an offline
   converter to a small project format (impulse responses per direction).
2. Choosing or interpolating the impulse responses of the nearest measured
   directions for each voice, every frame, without clicks (crossfade).
3. Convolution per voice and ear: partitioned FFT convolution of 128–512
   taps for up to 24 voices, or minimum-phase filters plus a separate time
   difference (cheaper).
4. A setting (`audio.hrtf = model | <file.sofa>`) and tests like those of
   `nr_audio3d_tests` (direction, time difference, level) with a synthetic
   SOFA file.

The quickest path is to pass a SOFA file to Steam Audio
(`src/audio/steamaudio.c`, `IPLHRTFSettings.sofaFileName`), which needs no
new code in the own engine.

## Validation (2026-12-22)

- Unit tests (`nr_audio3d_tests`): panning laws, the head model, ray queries,
  the `TSEG` decoder, the settings and the whole chain (a voice 5 m to the
  right is 1.4× louder in the right ear and reaches the left ear 29 samples,
  0.66 ms, later; on speakers a voice to the left comes out of the left
  speaker only).
- Scripted race (93.6 s, both engines, headphones and full ray tracing): the
  menus are identical to the console's output; in the race the correlation
  between the ears falls from 0.94 to 0.77–0.85 (the cars are placed); no
  non-finite samples; 5.1 with upmix fills all six channels. Window run on
  Direct3D 11 with 48 kHz headphone output.
- Repeated on 2026-12-28 (GCC, MSVC, AddressSanitizer): the unit tests pass,
  and the race with the disc still places 6 voices around the recorded camera
  at frame 5,600. The unit tests and the race test passed again on 2026-12-30.
- Split screen (2026-12-28): over 20 moments of a two-player race, all 131
  placed voices were on the side of the player they belong to, and of 48 pairs
  the louder one was always that of the nearer player. The sound of a
  one-player race is the same byte for byte as before the change (headphones
  and 7.1 with full ray tracing, and the console's output), and so is the
  console's output with two players. Both engines ran the two-player race, on
  headphones and in 7.1, without clipping. It was not judged by ear yet.

## Measured cost (2026-12-22)

Scripted race of 5,600 frames (93.4 s of game, of which 1,198 frames,
about 20 s, are racing), headless, one x86-64 core of the development PC,
headphones with full ray tracing. The engine counts every ray and times the
processing (`audio measured:` lines in the log at exit); the totals are the
process's CPU time (`time:` line), which other programs on the PC do not
distort the way wall time does.

| | Release (`-O3`) | Debug |
|---|---:|---:|
| Rays (own engine) | 189,995: occlusion 40,182, reflections 130,645, environment 19,168 | same |
| Rays per frame while racing | 159 (about 9,500 per second) | same |
| Time per ray (BVH over 27,784 triangles) | **0.69 µs** | 2.92 µs |
| All rays | 0.13 s (0.66 % of one core while racing) | 0.55 s |
| Sample processing (placement, echoes, reverb, output) | 0.93 s | 2.92 s |
| Whole audio processing, own engine | **1.06 s = 1.13 % of one core** (0.19 ms per frame of 16.7 ms) | 3.48 s = 3.72 % |
| The same at 48 kHz | 1.39 s = 1.49 % | 4.20 s = 4.49 % |
| Steam Audio (its simulation 1.30 s) | 2.11 s = 2.26 % | 2.67 s = 2.86 % |
| CPU time of the race: console audio → own engine | 20.8–21.2 s → 22.1–22.6 s | 74.5 s → 79.4 s |

In a window the emulation is paced at 59.8 frames per second, so the race
takes the same time; the processing only uses about 1 % more of one core
(Release). The first version (before the optimisation of 2026-12-22:
head-shadow filter without divisions, silent voices skipped, a plain copy
when no rate conversion is needed, the voice level cached in the SPU's
output path) took 4.33–4.43 s in Debug; now 3.48 s (-20 %). The rest could
move to a worker thread, off the emulation's core: done the same day.

With the audio thread (Release, the same race, headphones and full ray
tracing, wall time of the whole run):

| | Wall time | CPU time (all threads) |
|---|---:|---:|
| Console audio (no processing) | 23.2 s | 22.9 s |
| 3D audio on the emulation thread (`thread = 0`) | 24.2 s | 24.0 s |
| 3D audio on its own thread | **21.7–22.2 s** | 22.7–23.0 s |
| Steam Audio, emulation thread / own thread | 24.0 s / **21.6 s** | 24.4 s |

The race now takes no longer than with the console's audio: the audio work
runs on another core. The own engine's output is identical byte for byte
with and without the thread; Steam Audio's reflections differ slightly
between any two runs, even on one thread (its simulation samples rays at
random on its own threads).
