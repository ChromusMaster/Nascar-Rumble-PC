/* CHD (MAME "Compressed Hunks of Data") version 5 reader for CD images,
 * written for this project (see docs/FORMATS.md "CHD disc images").
 *
 * A CHD holds the disc as fixed-size hunks of CD frames (2352 bytes of
 * sector + 96 of subcode). Supported compression: cdlz (LZMA), cdzl
 * (deflate) and cdfl (FLAC, audio) - the chdman defaults - and the plain
 * lzma/zlib codecs; hunks stored uncompressed or as copies of another hunk.
 * Not supported: parent (delta) CHDs, versions before 5, zstd. Each hunk is
 * checked against the CRC-16 stored in the map. */
#ifndef NR_CHD_H
#define NR_CHD_H

#include "../common/common.h"

#define NR_CHD_FRAME 2448   /* 2352 sector + 96 subcode */

typedef struct nr_chd nr_chd;

typedef enum {
    NR_CHD_AUDIO = 0,
    NR_CHD_MODE1_RAW,     /* 2352 */
    NR_CHD_MODE2_RAW,     /* 2352 */
    NR_CHD_MODE1,         /* 2048 user data at the start of the frame */
    NR_CHD_MODE2,         /* 2336 (form mix) */
    NR_CHD_MODE2_FORM1,   /* 2048 */
    NR_CHD_MODE2_FORM2    /* 2324 */
} nr_chd_type;

typedef struct {
    int number;
    nr_chd_type type;
    u32 frames;         /* frames stored for the track (pregap included when pregap_stored) */
    u32 pregap;
    bool pregap_stored; /* PGTYPE starting with 'V': the pregap is part of `frames` */
    u32 postgap;
    u32 chd_frame;      /* first frame of the track in the CHD */
} nr_chd_track;

/* true if the file starts with the CHD signature */
bool nr_chd_is_chd(const char *path);
nr_chd *nr_chd_open(const char *path, char *err, size_t errlen);
void nr_chd_close(nr_chd *c);
int nr_chd_track_count(const nr_chd *c);
const nr_chd_track *nr_chd_track_get(const nr_chd *c, int index);
/* Reads CHD frame `frame` (sector + subcode, as stored: audio samples are
 * big-endian). False on a read or decompression error. */
bool nr_chd_read_frame(nr_chd *c, u32 frame, u8 out[NR_CHD_FRAME]);
/* bytes of sector data a frame of this type carries */
u32 nr_chd_type_size(nr_chd_type t);

/* exposed for the unit tests */
u16 nr_chd_crc16(const u8 *p, size_t n);
void nr_chd_ecc_generate(u8 sector[2352]);

#endif
