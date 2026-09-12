#include "seek/cursor.h"

#include "core/endian.h"

void dtl_seek_init(dtl_seek *s, const uint8_t *blob, size_t len)
{
    s->blob = blob;
    s->blob_len = len;
    s->pos = 0;
}

dtl_err dtl_seek_record(const dtl_seek *s, const uint8_t **payload,
                        uint16_t *rec_len)
{
    uint16_t len;

    if (s == NULL || payload == NULL || rec_len == NULL)
        return DTL_ERR_INVAL;
    if (s->blob_len - s->pos < DTL_SEEK_HDR)
        return DTL_ERR_TRUNCATED;

    len = dtl_endian_read_u16le(s->blob + s->pos);
    if ((size_t)len > s->blob_len - s->pos - DTL_SEEK_HDR)
        return DTL_ERR_TRUNCATED;

    *payload = s->blob + s->pos + DTL_SEEK_HDR;
    *rec_len = len;
    return DTL_OK;
}

dtl_err dtl_seek_jump(dtl_seek *s)
{
    int32_t  delta;
    int64_t  target;

    if (s == NULL)
        return DTL_ERR_INVAL;
    if (s->blob_len - s->pos < DTL_SEEK_HDR)
        return DTL_ERR_TRUNCATED;

    /* delta follows rec_len at the current position. */
    delta = (int32_t)dtl_endian_read_u32le(s->blob + s->pos + 2u);

    /*
     * Apply the signed delta in a wide signed type, then bound-check the result
     * against the blob as a signed range so a negative target is caught rather
     * than wrapping to a huge unsigned value.
     */
    target = (int64_t)s->pos + (int64_t)delta;
    /* The target must land within the blob. */
    if (target > (int64_t)s->blob_len)
        return DTL_ERR_RANGE;

    s->pos = (size_t)target;
    return DTL_OK;
}

size_t dtl_seek_pos(const dtl_seek *s)
{
    return s->pos;
}
