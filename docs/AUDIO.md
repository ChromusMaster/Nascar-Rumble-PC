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
3. **Track geometry.** When the game reads a `.TRK` file, its mesh (`TSEG`,
   [FORMATS.md](FORMATS.md)) is decoded and a bounding volume hierarchy is
   built for the rays (`src/audio/rtscene.c`): about 30,000 triangles per
   track.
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
     the listener becomes an echo with the path's delay, its direction and a
     softer top end (up to 4 per voice, faded in and out);
   - reverb: 16 rays from the listener measure how enclosed it is and the
     mean free path; Sabine's formula gives the reverb time and level of an
     8-line feedback delay network.
   The rays run on the processor (about 45,000 per second, a few percent of
   one core); no graphics card is involved.
5. **Output**: resampled to the device rate; the same resampler follows
   the drift between the emulated and the device clocks (at most ±0.5 %).

## Steam Audio

`engine = steam` uses Valve's Steam Audio (Apache-2.0) for the placed
voices: its HRTF or panning, its occlusion and air absorption on the track
mesh and, with `raytracing = full`, a listener-centred reflection simulation
convolved with the placed voices (every fourth frame, 2,048 rays, 4
bounces). The SDK is not part of this repository: build with
`-DNR_STEAMAUDIO=ON -DNR_STEAMAUDIO_SDK_DIR=<steamaudio folder>`
([BUILD.md](BUILD.md#steam-audio)) and put `phonon.dll` (Windows) or
`libphonon.so` (Linux) next to the programs. Without them the engine says
so in the log and uses its own processing.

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
- The time of the scripted race rose from 79 to 82 s with full ray tracing.
