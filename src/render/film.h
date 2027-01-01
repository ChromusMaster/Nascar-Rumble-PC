/* The films (24-bit pictures of the MDEC) without the marks of their
 * compression: `video.film_smoothing`.
 *
 * A film comes in blocks of 8x8 pixels, and its colour at half the width and
 * height: each colour covers 2x2 pixels. Enlarged to a window both show, as a
 * grid in the sky and as stairs along coloured edges. Here the colours are
 * spread between their centres, each pixel leaning towards those whose
 * brightness is like its own (so red paint does not run into the road), and
 * the small steps at the borders of the blocks, in brightness and in colour,
 * become slopes of four pixels. Steps too large to come from compression stay.
 * Written for this engine; the principles are those of every video decoder
 * (chroma upsampling, the deblocking of H.263 Annex J). */
#ifndef NR_FILM_H
#define NR_FILM_H

#include "../common/common.h"

/* px: w x h, red in the low byte, changed in place; the blocks start at its
 * corner. false: no memory, the picture stays as it is. */
bool nr_film_smooth(u32 *px, int w, int h);

#endif
