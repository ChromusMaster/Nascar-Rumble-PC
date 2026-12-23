/* Native decoders for NASCAR Rumble data formats (reverse engineered; see
 * docs/FORMATS.md). They operate on buffers read from the user's disc. */
#ifndef NR_FORMATS_H
#define NR_FORMATS_H

#include "../common/common.h"
#include <stdio.h>

typedef struct {
    int w, h;
    u32 *rgba;
} nr_image;
void nr_image_free(nr_image *img);

/* ---- BS (MDEC bitstream) -------------------------------------------- */
/* Huffman tables: standard Sony BS v1/v2 or Electronic Arts (VLC0 chunk). */
typedef struct {
    u16 value[0xE0];   /* MDEC value for each of the 224 huffman codes */
    bool ea;           /* true: values from a VLC0 chunk */
} nr_bs_table;

void nr_bs_table_standard(nr_bs_table *t);
/* vlc0 points to the 0x1C0 data bytes of a VLC0 chunk (after the 8-byte header) */
void nr_bs_table_ea(nr_bs_table *t, const u8 *vlc0);

/* Decodes a BS v1/v2 frame (8-byte header + bitstream) to MDEC RLE halfwords.
 * Returns number of halfwords written, or -1 on error. *blocks receives the
 * number of 8x8 blocks decoded. */
int nr_bs_decode(const u8 *bs, u32 len, const nr_bs_table *t, u16 *out, u32 out_cap, int *blocks, char *err, size_t errlen);

/* Exact reimplementation of the game's own BS decoder contract (header
 * copy, 64 x FE00 terminator, 1FFh end code in any block). */
int nr_bs_decode_game(const u8 *frame, u32 avail, const nr_bs_table *t, u16 *out, u32 cap);

/* Default MDEC quantisation table used by the game (captured from its MDEC(2)
 * command; identical to the PsyQ default / MPEG-1 intra matrix in zigzag order). */
extern const u8 nr_mdec_default_quant[64];
/* Decodes RLE halfwords into an RGBA picture (column-major macroblocks). */
int nr_mdec_rle_to_image(const u16 *rle, u32 n, int w, int h, nr_image *img);

/* ---- LSC (loading / help screens) ------------------------------------ */
bool nr_lsc_decode(const u8 *data, u32 len, nr_image *img, char *err, size_t errlen);

/* ---- CTRL/SHOC chunk container (.TRK, GLBLDATA.PSX) ---------------- */
void nr_ctrl_dump(const u8 *data, u32 len, FILE *out);
/* Extracts the payload of the n-th resource of a type (FourCC as text, e.g.
 * "TxtR"). Returns a malloc'd buffer or NULL. */
u8 *nr_ctrl_extract(const u8 *data, u32 len, const char *type, int nth, u32 *out_size);

/* ---- EA resources inside CTRL containers (eares.c) -------------------- */
/* Cpag texture page: level 0 (256x256; 4-bit PIX4 or 8-bit PDAT indices)
 * coloured region by region with each region's palette; colour 0 is
 * transparent. */
bool nr_cpag_decode(const u8 *res, u32 len, nr_image *img, int *regions, int *palettes, char *err, size_t errlen);
/* Ctrk: points (x, y, z) of the TCRV centre line (x and z unsigned 16-bit,
 * y signed); returns how many the chunk holds (at most max are copied) or
 * -1. */
int nr_ctrk_centerline(const u8 *res, u32 len, s32 (*pts)[3], int max);
/* Ctrk TTEX: one 12-byte record per texture region of the mesh: the u, v of
 * its four corners on a 256x256 page, and the page (low byte: the Cpag in
 * the order of the container, 0 = first). A TSEG face names its record with
 * the low 11 bits of its last field (checked by drawing GR1 from above with
 * the mean colours: road, rock faces, grass and buildings in place).
 * Returns how many the chunk holds (at most max are copied) or -1. */
typedef struct { u8 uv[4][2]; u32 page; } nr_track_tex;
int nr_ctrk_textures(const u8 *res, u32 len, nr_track_tex *out, int max);
#define NR_TRACK_TEX_INDEX 0x7FFu
/* mean colour of the opaque texels of a region (page from nr_cpag_decode) */
bool nr_track_tex_color(const nr_image *page, const nr_track_tex *t, u8 rgb[3]);
/* Ctrk: the road and scenery mesh of the TSEG chunks in world units (the
 * coordinates of the race objects: TCRV points x 32, y up). Quads are split
 * into triangles; tex is the face's last 16-bit field (texture/mode). */
typedef struct {
    s32 (*v)[3];
    u32 nv;
    u32 (*tri)[3];
    u16 *tex;
    u32 ntri;
    u32 nseg;
} nr_track_mesh;
bool nr_ctrk_mesh(const u8 *res, u32 len, nr_track_mesh *m);
void nr_track_mesh_free(nr_track_mesh *m);

/* ---- SWVR (.AV) and WVE ----------------------------------------------- */
int nr_swvr_dump(const u8 *data, u32 len, FILE *out);
int nr_swvr_to_wav(const u8 *data, u32 len, const char *wav_path, FILE *log);

/* ---- SPU-ADPCM --------------------------------------------------------- */
typedef struct { s32 h1, h2; } nr_adpcm_state;
/* Decodes one 16-byte SPU-ADPCM block (or 15-byte variant without the flag
 * byte when has_flags=false) into 28 samples. Returns the flag byte. */
u8 nr_adpcm_decode_block(const u8 *blk, bool has_flags, nr_adpcm_state *st, s16 out[28]);
/* Encodes 28 samples into a 16-byte block with the given flag byte. */
void nr_adpcm_encode_block(const s16 in[28], u8 flags, nr_adpcm_state *st, u8 out[16]);
/* RIFF WAVE (PCM 8/16-bit, mono or stereo) -> malloc'd interleaved samples */
s16 *nr_wav_read(const u8 *data, size_t len, int *channels, int *rate, u32 *frames);
/* channel ch of an interleaved input stretched to exactly out_frames */
void nr_resample_fit(const s16 *in, u32 in_frames, int channels, int ch, s16 *out, u32 out_frames);

#endif
