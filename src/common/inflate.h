/* DEFLATE decoder (RFC 1951), written for this project. Used by the CHD disc
 * reader (raw deflate streams) and the PNG reader of the asset packs (zlib
 * streams, RFC 1950). No allocation: the caller gives the output buffer. */
#ifndef NR_INFLATE_H
#define NR_INFLATE_H

#include "common.h"

/* Decodes a raw deflate stream from src into dst. Returns true when the
 * final block ended without error and the output fitted; *out_len receives
 * the bytes written and *in_used (may be NULL) the bytes of src consumed
 * (rounded up to a whole byte). */
bool nr_inflate_raw(const u8 *src, size_t src_len, u8 *dst, size_t dst_cap, size_t *out_len, size_t *in_used);

/* zlib wrapper (2-byte header, deflate data, Adler-32 checked). */
bool nr_inflate_zlib(const u8 *src, size_t src_len, u8 *dst, size_t dst_cap, size_t *out_len);

#endif
