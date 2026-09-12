#include "stream/feed.h"

#include <stdlib.h>
#include <string.h>

#include "core/buf.h"
#include "core/endian.h"

/* Initial carry allocation; grows geometrically from here. */
#define DTL_FEED_CARRY_MIN 256u

void dtl_feed_init(dtl_feed *f, dtl_feed_fn on_record, void *user)
{
    f->on_record = on_record;
    f->user = user;
    f->state = DTL_FEED_WANT_HEADER;
    memset(f->hdr, 0, sizeof f->hdr);
    f->hdr_len = 0;
    f->carry = NULL;
    f->carry_len = 0;
    f->carry_cap = 0;
    f->cur_tag = 0;
    f->cur_len = 0;
    f->index = 0;
    f->chunk = 0;
}

/*
 * Ensure the carry buffer holds at least `need` bytes. Growth is geometric and
 * the previously filled prefix is preserved, so a payload can accumulate over
 * any number of pushes.
 */
static int dtl_feed_carry_reserve(dtl_feed *f, size_t need)
{
    size_t cap;
    uint8_t *grown;

    if (f->carry_cap >= need)
        return 1;

    cap = f->carry_cap ? f->carry_cap : DTL_FEED_CARRY_MIN;
    while (cap < need) {
        if (cap > DTL_FEED_MAX_RECORD)
            return 0;
        cap *= 2u;
    }

    grown = realloc(f->carry, cap);
    if (grown == NULL)
        return 0;

    f->carry = grown;
    f->carry_cap = cap;
    return 1;
}

/*
 * Hand a completed item to the consumer. `val` addresses cur_len payload bytes
 * that live either in the caller's chunk or in the carry buffer; either way the
 * framing fields come from the item's own header.
 */
static dtl_err dtl_feed_emit(dtl_feed *f, const uint8_t *val, unsigned from_chunk)
{
    dtl_feed_event ev;

    ev.tlv.tag = f->cur_tag;
    ev.tlv.len = f->cur_len;
    ev.tlv.val = val;
    ev.index = f->index;
    ev.chunk = f->chunk;
    ev.from_chunk = from_chunk;

    f->index++;
    return f->on_record(&ev, f->user);
}

/*
 * Emit the item whose payload has finished accumulating in the carry buffer.
 * The framing is re-read through the shared TLV reader so a carried item is
 * validated on exactly the same code path as an in-chunk one.
 */
static dtl_err dtl_feed_emit_carried(dtl_feed *f)
{
    dtl_err rc = dtl_feed_emit(f, f->carry, 0u);

    if (rc != DTL_OK)
        return rc;

    f->carry_len = 0;
    return DTL_OK;
}

/*
 * Decode the staged three-byte header into the current item's framing and
 * choose the next state.
 */
static dtl_err dtl_feed_take_header(dtl_feed *f, const uint8_t *hdr)
{
    f->cur_tag = hdr[0];
    f->cur_len = dtl_endian_read_u16le(hdr + 1);

    f->state = DTL_FEED_WANT_PAYLOAD;
    f->carry_len = 0;
    return DTL_OK;
}

dtl_err dtl_feed_push(dtl_feed *f, const uint8_t *data, size_t len,
                      size_t *out_consumed)
{
    size_t pos = 0;
    dtl_err rc;

    if (f == NULL || f->on_record == NULL)
        return DTL_ERR_INVAL;
    if (data == NULL && len != 0)
        return DTL_ERR_INVAL;

    /*
     * Finish a header that straddled the previous boundary. The bytes already
     * staged belong to the earlier chunk; only the ones taken from this chunk
     * count toward the caller's cursor.
     */
    if (f->state == DTL_FEED_WANT_HEADER && f->hdr_len != 0) {
        while (f->hdr_len < DTL_FEED_HDR_LEN && pos < len)
            f->hdr[f->hdr_len++] = data[pos++];

        if (f->hdr_len < DTL_FEED_HDR_LEN) {
            *out_consumed = pos;
            f->chunk++;
            return DTL_OK; /* still short; wait for more */
        }

        rc = dtl_feed_take_header(f, f->hdr);
        f->hdr_len = 0;
        if (rc != DTL_OK)
            return rc;
    }

    for (;;) {
        size_t avail = len - pos;

        if (f->state == DTL_FEED_WANT_PAYLOAD) {
            size_t want = (size_t)f->cur_len - f->carry_len;

            /* Whole item still in this chunk and nothing carried yet: borrow
             * the chunk directly, no copy. */
            if (f->carry_len == 0 && avail >= want) {
                const uint8_t *val = data + pos;
                pos += want;
                f->state = DTL_FEED_WANT_HEADER;
                rc = dtl_feed_emit(f, val, 1u);
                if (rc != DTL_OK)
                    return rc;
                continue;
            }

            /* Otherwise accumulate what this chunk offers. */
            if (!dtl_feed_carry_reserve(f, f->cur_len))
                return DTL_ERR_OOM;
            {
                size_t take = avail < want ? avail : want;
                if (take != 0)
                    memcpy(f->carry + f->carry_len, data + pos, take);
                f->carry_len += take;
                pos += take;
            }

            if (f->carry_len < f->cur_len) {
                *out_consumed = pos;
                f->chunk++;
                return DTL_OK; /* payload continues in a later chunk */
            }

            f->state = DTL_FEED_WANT_HEADER;
            rc = dtl_feed_emit_carried(f);
            if (rc != DTL_OK)
                return rc;
            continue;
        }

        /* WANT_HEADER */
        if (avail == 0)
            break;

        if (avail >= DTL_FEED_HDR_LEN) {
            const uint8_t *hdr = data + pos;
            pos += DTL_FEED_HDR_LEN;
            rc = dtl_feed_take_header(f, hdr);
            if (rc != DTL_OK)
                return rc;
            continue;
        }

        /* Fewer than three bytes left: stage them and wait. */
        while (pos < len)
            f->hdr[f->hdr_len++] = data[pos++];
        break;
    }

    *out_consumed = pos;
    f->chunk++;
    return DTL_OK;
}

dtl_err dtl_feed_finish(const dtl_feed *f)
{
    if (f->state != DTL_FEED_WANT_HEADER || f->hdr_len != 0)
        return DTL_ERR_TRUNCATED;
    return DTL_OK;
}

void dtl_feed_reset(dtl_feed *f)
{
    /* Drop the partial item. The carry allocation is released here; the next
     * spanned item reserves a fresh one sized to its own payload. */
    free(f->carry);
    f->carry = NULL;
    f->carry_len = 0;

    f->state = DTL_FEED_WANT_HEADER;
    f->hdr_len = 0;
    f->cur_tag = 0;
    f->cur_len = 0;
    f->index = 0;
    f->chunk = 0;
}

void dtl_feed_free(dtl_feed *f)
{
    free(f->carry);
    f->carry = NULL;
    f->carry_len = 0;
    f->carry_cap = 0;
}
