#include "delta/frame.h"

#include <string.h>

#include "core/buf.h"

dtl_err dtl_delta_frame_decode(dtl_arena *a, const uint8_t *in, size_t in_len,
                               dtl_delta_frame *out)
{
    dtl_buf b;
    uint32_t base_bits;
    uint16_t seek_bits;
    uint16_t count;
    int32_t  base;
    int16_t  seek;
    size_t   total;
    int32_t *samples;
    int32_t  cur;
    uint16_t i;
    size_t   pos;
    dtl_err  rc;

    if (a == NULL || out == NULL || (in == NULL && in_len != 0))
        return DTL_ERR_INVAL;

    dtl_buf_init(&b, in, in_len);

    if ((rc = dtl_buf_read_u32(&b, &base_bits)) != DTL_OK)
        return rc;
    if ((rc = dtl_buf_read_u16(&b, &seek_bits)) != DTL_OK)
        return rc;
    if ((rc = dtl_buf_read_u16(&b, &count)) != DTL_OK)
        return rc;

    base = (int32_t)base_bits;
    seek = (int16_t)seek_bits;

    /*
     * The reconstructed series spans seek..seek+count. Bound that extent by the
     * sample cap; a seek beyond the cap is rejected here.
     */
    if (seek + (int)count > (int)DTL_DELTA_MAX_SAMPLES)
        return DTL_ERR_RANGE;
    total = (size_t)(seek + (int)count);
    if (total == 0)
        return DTL_ERR_RANGE;

    /* The deltas must all be present. */
    if ((size_t)count * 2u > dtl_buf_remaining(&b))
        return DTL_ERR_TRUNCATED;

    samples = dtl_arena_alloc(a, total * sizeof(*samples));
    if (samples == NULL)
        return DTL_ERR_OOM;
    memset(samples, 0, total * sizeof(*samples));

    /* Reconstruct: samples[seek] = base, then each delta accumulates. */
    cur = base;
    pos = (size_t)seek;
    samples[pos++] = cur;
    for (i = 1; i < count; i++) {
        uint16_t d_bits;
        int16_t  d;
        if ((rc = dtl_buf_read_u16(&b, &d_bits)) != DTL_OK)
            return rc;
        /* first delta already consumed conceptually as the base; read the rest */
        d = (int16_t)d_bits;
        cur = cur + d;
        samples[pos++] = cur;
    }

    out->samples = samples;
    out->count = total;
    return DTL_OK;
}
