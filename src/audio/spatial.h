/* Audio output processing (own code, optional Steam Audio backend): the
 * SPU's output path (psx.h nr_spu_frame) becomes the device signal.
 *  - quality: output at 44.1/48/96 kHz with a windowed-sinc resampler, the
 *    share of the console reverb, 5.1/7.1 output with optional upmix;
 *  - 3D: the voices the game plays for objects in the world are placed at
 *    those objects (gamestate.h) around the listener (the camera): panning
 *    on speakers, head-related filtering (HRTF) on headphones. A split
 *    screen has two listeners; as on the console player 1 keeps the left
 *    half and player 2 the right one, with the directions inside it;
 *  - ray tracing on the track mesh: occlusion, early reflections and a late
 *    reverb that follows the surroundings (tunnels, walls).
 * The game's own levels (distance, mix) are kept: only the direction and the
 * acoustics are added. Nothing here changes the emulation. */
#ifndef NR_SPATIAL_H
#define NR_SPATIAL_H

#include "../common/common.h"
#include "../psx/psx.h"

enum { NR_SPATIAL_OFF = 0, NR_SPATIAL_SPEAKERS = 1, NR_SPATIAL_HEADPHONES = 2 };
enum { NR_RT_OFF = 0, NR_RT_OCCLUSION = 1, NR_RT_FULL = 2 };
enum { NR_AUDIO_ENGINE_OWN = 0, NR_AUDIO_ENGINE_STEAM = 1 };
/* surface materials of the track mesh, guessed from the colour of each face's
 * texture (nr_spatial_material): hard (asphalt, concrete, rock, metal),
 * soil (earth, sand, gravel), vegetation, water, unknown */
enum { NR_MAT_UNKNOWN = 0, NR_MAT_HARD, NR_MAT_SOIL, NR_MAT_VEGETATION, NR_MAT_WATER, NR_MAT_COUNT };
/* absorption of each material at low, mid and high frequencies (approximate
 * textbook values for outdoor surfaces) */
extern const float nr_spatial_absorption[NR_MAT_COUNT][3];

typedef struct {
    int out_rate;        /* 44100, 48000 or 96000 */
    int out_channels;    /* 2, 6 (5.1) or 8 (7.1); headphones always 2 */
    int mode;            /* NR_SPATIAL_* */
    int raytrace;        /* NR_RT_* */
    int engine;          /* NR_AUDIO_ENGINE_* */
    bool upmix;          /* 5.1/7.1: spread the stereo bed to centre, surrounds and LFE */
    float reverb_level;  /* ray-traced reverb, 0..2 (1 = default) */
} nr_spatial_cfg;

#define NR_SPATIAL_LISTENERS 2

typedef struct {
    bool valid;
    float pos[3];                /* metres */
    float right[3], up[3], fwd[3];
} nr_spatial_listener;

typedef struct {
    bool placed;
    u8 listener;                 /* the one that hears it */
    float pos[3];                /* metres */
} nr_spatial_source;

typedef struct nr_spatial nr_spatial;

/* NULL with a message on failure; the Steam Audio engine falls back to the
 * own one (with a message in *err) when phonon cannot be loaded */
nr_spatial *nr_spatial_create(const nr_spatial_cfg *cfg, char *err, size_t errlen);
void nr_spatial_destroy(nr_spatial *s);
const nr_spatial_cfg *nr_spatial_config(const nr_spatial *s);
const char *nr_spatial_engine_name(const nr_spatial *s);
/* the material of a surface from the mean colour of its texture (0..255) */
u8 nr_spatial_material(u8 r, u8 g, u8 b);
/* the track mesh in metres (NULL clears) with a material per triangle (mat
 * may be NULL: all unknown); builds the ray tracing scene */
void nr_spatial_set_mesh(nr_spatial *s, const float (*v)[3], u32 nv, const u32 (*tri)[3], u32 ntri, const u8 *mat);
/* once per video frame: the listeners (the second one valid only in a split
 * screen) and the 24 voices */
void nr_spatial_update(nr_spatial *s, const nr_spatial_listener l[NR_SPATIAL_LISTENERS], const nr_spatial_source src[24]);
/* n input frames (44.1 kHz) -> output frames (out_channels interleaved s16 at
 * out_rate) written to out (capacity cap frames). queued: frames already
 * waiting at the device, for the clock drift control (pass 0 offline). */
u32 nr_spatial_process(nr_spatial *s, const nr_spu_frame *in, u32 n, u32 queued, s16 *out, u32 cap);

/* measurements since creation (wall-clock time of this process) */
typedef struct {
    u64 frames;              /* nr_spatial_update calls */
    u64 samples;             /* input samples processed (44.1 kHz) */
    u64 rays_occlusion, rays_reflection, rays_environment;
    u64 ns_rays;             /* time inside the ray queries' callers */
    u64 ns_update;           /* whole nr_spatial_update */
    u64 ns_process;          /* whole nr_spatial_process (blocks + resampler) */
} nr_spatial_stats;
void nr_spatial_get_stats(const nr_spatial *s, nr_spatial_stats *out);

/* building blocks, exposed for the tests */
void nr_spatial_pan_speakers(int channels, float azimuth_deg, float gains[8]);
/* the same inside one half of the room: side -1 left, +1 right */
void nr_spatial_pan_half(int channels, float azimuth_deg, int side, float gains[8]);
void nr_spatial_itd_ild(float azimuth_deg, float itd_s[2], float shadow_alpha[2]);

#endif
