/* Audio output of the engine (window and headless): either the SPU's stereo
 * output as before, or, when any [audio] setting asks for it, the output path
 * of the SPU processed by spatial.h (rate, channels, interpolation, 3D
 * placement of the game's voices, ray-traced acoustics on the track mesh).
 * The game objects come from gamestate.h; the track mesh from the .TRK file
 * the game loaded (formats.h nr_ctrk_mesh). Nothing changes the emulation. */
#ifndef NR_AUDIO_OUT_H
#define NR_AUDIO_OUT_H

#include "../common/common.h"

typedef struct {
    int rate;          /* 44100, 48000, 96000 */
    int channels;      /* 2, 6, 8 */
    int interp;        /* NR_SPU_INTERP_* */
    int game_reverb;   /* share of the console reverb, % (100 = as the console) */
    int spatial;       /* NR_SPATIAL_* */
    int raytrace;      /* NR_RT_* */
    int engine;        /* NR_AUDIO_ENGINE_* */
    bool upmix;
    int reverb;        /* ray-traced reverb level, % */
    bool thread;       /* process on a thread of its own (default) */
} nr_audio_opts;

void nr_audio_opts_defaults(nr_audio_opts *o);
/* one setting ("spatial", "headphones"); false if the key or value is unknown */
bool nr_audio_opt_parse(nr_audio_opts *o, const char *key, const char *value);
/* true when the processed path is needed (anything but the defaults) */
bool nr_audio_opts_active(const nr_audio_opts *o);
/* "headphones, ray tracing full, own engine, 48000 Hz stereo" */
void nr_audio_opts_describe(const nr_audio_opts *o, const char *engine, char *out, size_t n);

struct nr_app;
typedef struct nr_audio_out nr_audio_out;

/* NULL when the defaults are kept (the caller uses spu_pull_audio) */
nr_audio_out *nr_audio_out_create(struct nr_app *a);
void nr_audio_out_destroy(nr_audio_out *o, struct nr_app *a);
int nr_audio_out_rate(const nr_audio_out *o);
int nr_audio_out_channels(const nr_audio_out *o);
/* once per emulated frame, after the frame ran */
void nr_audio_out_frame(nr_audio_out *o, struct nr_app *a);
/* processed frames (channels interleaved) for the device; queued: frames
 * waiting at the device (0 offline). With the audio thread, what it has
 * finished so far (it runs about one frame behind the emulation). */
u32 nr_audio_out_pull(nr_audio_out *o, struct nr_app *a, u32 queued, s16 *out, u32 cap);
/* waits until the audio thread has processed every frame given to it */
void nr_audio_out_sync(nr_audio_out *o);

#endif
