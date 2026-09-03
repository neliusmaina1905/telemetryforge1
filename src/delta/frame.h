#ifndef DTL_DELTA_FRAME_H
#define DTL_DELTA_FRAME_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"

/*
 * delta/frame -- a signed-delta sample frame decoder.
 *
 * A sensor channel is transmitted as a base value plus a run of signed deltas,
 * with a small header giving a seek offset into the reconstructed series (for
 * partial frames that resume a longer stream). This module reconstructs the
 * absolute samples into a caller-visible array.
 *
 * Wire layout, little-endian:
 *
 *   base    i32     first absolute sample
 *   seek    i16     starting index into the output the first sample lands at
 *                   (0 for a full frame; a resumed frame may start mid-array)
 *   count   u16     number of deltas that follow
 *   deltas  count x i16   signed per-sample deltas
 *
 * The decoder allocates an output array of (seek + count) samples and writes the
 * reconstructed series starting at index `seek`. seek is signed on the wire
 * because a malformed frame could carry a negative value; the decoder must
 * reject that before using it as an index.
 */

/* Cap on the reconstructed sample count. */
#define DTL_DELTA_MAX_SAMPLES 65536u

typedef struct dtl_delta_frame {
    int32_t *samples;   /* arena-allocated reconstructed series              */
    size_t   count;     /* number of samples produced                        */
} dtl_delta_frame;

/*
 * dtl_delta_frame_decode -- decode a frame from in[0..in_len). Fills *out.
 * Returns DTL_ERR_TRUNCATED, DTL_ERR_RANGE (bad seek/count), or DTL_OK.
 */
dtl_err dtl_delta_frame_decode(dtl_arena *a, const uint8_t *in, size_t in_len,
                               dtl_delta_frame *out);

#endif /* DTL_DELTA_FRAME_H */
