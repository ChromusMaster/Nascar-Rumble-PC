/* Asset packs of mods (docs/MODS.md "Asset packs"): sounds and audio
 * streams here, textures in render/texrep.h. The idea of replacing assets by
 * a hash of what the game hands to the hardware comes from the RecompOne
 * project; this is this project's own implementation.
 *
 *   mods/<pack>/sounds/<hash>.wav              an SPU sample (sound effect)
 *   mods/<pack>/audio/<FILE.AV>/<stream>.wav   a stream of an .AV file
 *                                              (music or speech)
 *   mods/<pack>/textures/<index>_<clut>.png    a texture (texrep.h)
 *
 * With a dump folder, the textures and SPU samples the game uses are written
 * there under the names a pack uses (the starting point for a pack). One
 * instance per process; used from the emulation thread. */
#ifndef NR_ASSETS_H
#define NR_ASSETS_H

#include "../common/common.h"
#include "../disc/disc.h"

void nr_assets_reset(void);
/* loads sounds/, audio/ and textures/ of a mod folder; audio streams are
 * re-encoded into the .AV files and served by the virtual CD layer */
void nr_assets_load_mod(const char *moddir, const char *rel, nr_disc *disc);
void nr_assets_set_dump(const char *dir);
bool nr_assets_sounds_active(void);
/* psx_host.sound_lookup */
const s16 *nr_assets_sound(void *user, const u8 *adpcm, u32 bytes, u16 pitch, u32 *samples);
/* identity of an SPU sample: FNV-1a 64 of its length and bytes, with the
 * loop bits of the flag bytes ignored (the game may rewrite them) */
u64 nr_assets_sample_hash(const u8 *adpcm, u32 bytes);
/* playback rate of the music streams (VAGM): SPU pitch 052Ch, measured on
 * this engine (docs/FORMATS.md) */
#define NR_ASSETS_MUSIC_RATE 14262
/* re-encodes the streams of an .AV file (data) named in names (without
 * ".stream"), from interleaved PCM of the given rate; returns how many
 * were replaced. Music (stereo) is resampled to NR_ASSETS_MUSIC_RATE and
 * cut or padded with silence to the original length; mono clips (speech)
 * are stretched to the original length. */
int nr_assets_replace_streams(u8 *data, u32 len, const char *const *names, const s16 *const *pcm, const u32 *frames,
                              const int *channels, const int *rates, int n);

#endif
