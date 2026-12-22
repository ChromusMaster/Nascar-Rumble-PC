/* Decoders used by the CHD reader (chd.c), written for this project from the
 * public format descriptions: the LZMA specification (Igor Pavlov, public
 * domain) and the FLAC format (RFC 9639). Internal to src/disc. */
#ifndef NR_CHD_CODEC_H
#define NR_CHD_CODEC_H

#include "../common/common.h"

/* Raw LZMA stream (no header) with literal context bits lc, literal position
 * bits lp and position bits pb, decoded until dst_len bytes are produced.
 * The output buffer is the dictionary. False on a malformed stream. */
bool nr_lzma_decode(const u8 *src, size_t src_len, u8 *dst, size_t dst_len, int lc, int lp, int pb);

/* FLAC frames (no stream header) of 16-bit stereo audio, decoded until
 * dst_len bytes of interleaved samples are produced, each sample written
 * big-endian (high byte first) as CHD stores CD audio. *used receives the
 * bytes of src consumed. False on a malformed stream. */
bool nr_flac_decode_be16(const u8 *src, size_t src_len, u8 *dst, size_t dst_len, size_t *used);

#endif
