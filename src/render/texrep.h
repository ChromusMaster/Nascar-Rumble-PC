/* Texture replacement (asset packs of mods, docs/MODS.md "Asset packs").
 *
 * A texture is identified when the emulated GPU records a textured
 * primitive: its texel rectangle is widened to the whole rectangle the CPU
 * uploaded to VRAM that contains it (so every primitive using one picture
 * gets the same identity), and two 64-bit hashes are taken from the console
 * VRAM: of the texels (index) and of the palette (clut, 0 for 15-bit
 * textures). mods/<pack>/textures/<index>_<clut>.png replaces that picture
 * with that palette; <index>.png replaces it with any palette. The PNG may be
 * larger than the original (higher resolution); its alpha says how each
 * texel is drawn: 0 transparent, 255 opaque, anything else semi-transparent
 * (the console's STP bit). With a dump folder, the pictures the game uses
 * are written there under those names and with that alpha convention.
 *
 * Loaded pictures are packed into one RGBA atlas of NR_TEXREP_ATLAS pixels
 * per side that the GPU renderers keep a copy of; a recorded primitive
 * carries the entry number (nr_rcmd.rep) and its source rectangle. Areas the
 * GPU itself draws into (render targets) are never replaced. One instance per
 * process, used from the emulation thread. The idea comes from the RecompOne
 * project; this is this project's own implementation. */
#ifndef NR_TEXREP_H
#define NR_TEXREP_H

#include "rlist.h"

#define NR_TEXREP_ATLAS 4096

typedef struct {
    int ax, ay, w, h;   /* place in the atlas */
    const u32 *rgba;    /* w x h, R in the low byte */
} nr_texrep_image;

void nr_texrep_reset(void);
/* adds the PNG files of a pack folder (rel: the mod name, for messages) */
void nr_texrep_load_dir(const char *dir, const char *rel);
void nr_texrep_set_dump(const char *dir);
bool nr_texrep_active(void);

/* emulated GPU: CPU uploads to VRAM, fills/copies and drawing */
void nr_texrep_vram_upload(int x, int y, int w, int h);
void nr_texrep_vram_write(int x, int y, int w, int h);
void nr_texrep_vram_draw(int x0, int y0, int x1, int y1);
/* a textured primitive being recorded: sets c->rep (0 = none) and its
 * source rectangle (c->rep_u0..) */
void nr_texrep_resolve(const u16 *vram, nr_rcmd *c);

/* a picture of a mod's model: its entry in the atlas, 0 = cannot be used */
int nr_texrep_add(const char *dir, const char *name);

/* the same for pixels made by the engine itself (R in the low byte; copied).
 * Does not turn the replacement of the game's textures on */
int nr_texrep_add_pixels(const u32 *rgba, int w, int h);

/* renderers: number of pictures placed in the atlas so far and each one
 * (entry numbers start at 1, in placement order) */
int nr_texrep_placed(void);
bool nr_texrep_image_get(int entry, nr_texrep_image *out);

#endif
