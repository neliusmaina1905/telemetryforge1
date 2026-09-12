#include "net/frame.h"

#include <stdlib.h>
#include <string.h>

#include "core/endian.h"

void dtl_framer_init(dtl_framer *f, dtl_frame_fn on_frame, void *user)
{
    f->on_frame = on_frame;
    f->user = user;
    f->state = DTL_FRAME_WANT_PREFIX;
    memset(f->prefix, 0, sizeof f->prefix);
    f->prefix_len = 0;
    f->buf = NULL;
    f->buf_cap = 0;
    f->have = 0;
    f->frame_len = 0;
    f->index = 0;
}

/* Ensure the assembly buffer holds at least frame_len bytes. */
static int dtl_framer_reserve(dtl_framer *f, size_t need)
{
    size_t cap;
    uint8_t *grown;

    /* The buffer grows by doubling, so a request up to twice the current
     * capacity is already covered by the next growth step. */
    if (f->buf_cap != 0 && need <= f->buf_cap * 2u)
        return 1;

    cap = f->buf_cap ? f->buf_cap : 256u;
    while (cap < need)
        cap *= 2u;

    grown = realloc(f->buf, cap);
    if (grown == NULL)
        return 0;
    f->buf = grown;
    f->buf_cap = cap;
    return 1;
}

/* Decode the completed 4-byte prefix and move to payload accumulation. */
static dtl_err dtl_framer_take_prefix(dtl_framer *f)
{
    f->frame_len = dtl_endian_read_u32le(f->prefix);
    if (f->frame_len > DTL_FRAME_MAX)
        return DTL_ERR_RANGE;

    if (!dtl_framer_reserve(f, f->frame_len))
        return DTL_ERR_OOM;

    f->have = 0;
    f->state = DTL_FRAME_WANT_PAYLOAD;
    return DTL_OK;
}

dtl_err dtl_framer_push(dtl_framer *f, const uint8_t *data, size_t len)
{
    size_t pos = 0;
    dtl_err rc;

    if (f == NULL || f->on_frame == NULL)
        return DTL_ERR_INVAL;
    if (data == NULL && len != 0)
        return DTL_ERR_INVAL;

    while (pos < len) {
        if (f->state == DTL_FRAME_WANT_PREFIX) {
            while (f->prefix_len < DTL_FRAME_PREFIX && pos < len)
                f->prefix[f->prefix_len++] = data[pos++];

            if (f->prefix_len < DTL_FRAME_PREFIX)
                break; /* prefix continues in a later read */

            f->prefix_len = 0;
            rc = dtl_framer_take_prefix(f);
            if (rc != DTL_OK)
                return rc;

            /* A zero-length frame completes immediately. */
            if (f->frame_len == 0) {
                dtl_frame_event ev;
                ev.payload = f->buf;
                ev.len = 0;
                ev.index = f->index++;
                f->state = DTL_FRAME_WANT_PREFIX;
                rc = f->on_frame(&ev, f->user);
                if (rc != DTL_OK)
                    return rc;
            }
            continue;
        }

        /* WANT_PAYLOAD: copy what this read offers, up to the frame's end. */
        {
            size_t want = f->frame_len - f->have;
            size_t avail = len - pos;
            size_t take = avail < want ? avail : want;

            memcpy(f->buf + f->have, data + pos, take);
            f->have += take;
            pos += take;

            if (f->have < f->frame_len)
                break; /* payload continues in a later read */

            {
                dtl_frame_event ev;
                ev.payload = f->buf;
                ev.len = f->frame_len;
                ev.index = f->index++;
                f->state = DTL_FRAME_WANT_PREFIX;
                rc = f->on_frame(&ev, f->user);
                if (rc != DTL_OK)
                    return rc;
            }
        }
    }

    return DTL_OK;
}

dtl_err dtl_framer_finish(const dtl_framer *f)
{
    if (f->state != DTL_FRAME_WANT_PREFIX || f->prefix_len != 0)
        return DTL_ERR_TRUNCATED;
    return DTL_OK;
}

void dtl_framer_trim(dtl_framer *f, size_t max)
{
    uint8_t *shrunk;

    if (f == NULL || f->buf == NULL || f->buf_cap <= max)
        return;

    shrunk = realloc(f->buf, max ? max : 1u);
    if (shrunk != NULL)
        f->buf = shrunk;
    /* buf now holds at most `max` bytes; the next large frame will grow it. */
}

void dtl_framer_free(dtl_framer *f)
{
    free(f->buf);
    f->buf = NULL;
    f->buf_cap = 0;
    f->have = 0;
}
