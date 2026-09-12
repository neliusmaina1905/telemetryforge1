#include "stream/session.h"

#include <string.h>

#include "records/registry.h"

/* Grow an arena-backed vector geometrically, preserving the filled prefix. */
static int dtl_session_grow(dtl_arena *a, void **base, size_t *cap,
                            size_t count, size_t elem, size_t seed)
{
    size_t new_cap = *cap ? *cap * 2u : seed;
    void *grown;

    if (new_cap > SIZE_MAX / elem)
        return 0;
    grown = dtl_arena_alloc(a, new_cap * elem);
    if (grown == NULL)
        return 0;
    if (count != 0)
        memcpy(grown, *base, count * elem);
    *base = grown;
    *cap = new_cap;
    return 1;
}

/*
 * Parse everything framed since the last burst boundary and append the results
 * to the record vector. Items that fail typed parsing are counted and skipped;
 * a bad record does not poison the rest of the burst.
 */
static dtl_err dtl_session_drain(dtl_session *s)
{
    size_t i;

    for (i = 0; i < s->pending_count; i++) {
        const dtl_session_item *it = &s->pending[i];
        dtl_tlv tlv;
        dtl_record rec;

        tlv.tag = it->tag;
        tlv.len = it->len;
        tlv.val = it->val;

        if (dtl_record_parse(&tlv, s->a, &rec) != DTL_OK) {
            s->parse_errors++;
            continue;
        }

        if (s->rec_count == s->rec_cap) {
            if (!dtl_session_grow(s->a, (void **)&s->recs, &s->rec_cap,
                                  s->rec_count, sizeof(*s->recs), 64u))
                return DTL_ERR_OOM;
        }
        s->recs[s->rec_count++] = rec;
    }

    s->pending_count = 0;
    return DTL_OK;
}

/*
 * Feed callback: record the item's framing so the burst can parse it later.
 */
static dtl_err dtl_session_on_item(const dtl_feed_event *ev, void *user)
{
    dtl_session *s = user;
    dtl_session_item *it;

    if (s->pending_count == s->pending_cap) {
        if (!dtl_session_grow(s->a, (void **)&s->pending, &s->pending_cap,
                              s->pending_count, sizeof(*s->pending), 64u))
            return DTL_ERR_OOM;
    }

    it = &s->pending[s->pending_count++];
    it->tag = ev->tlv.tag;
    it->len = ev->tlv.len;

    if (ev->from_chunk) {
        /* A chunk borrow addresses the caller's receive buffer, which holds
         * still while the burst it belongs to is assembled. */
        it->val = ev->tlv.val;
    } else {
        /* The carry buffer is reused by the next spanned item, so a carried
         * payload is copied into the arena before the burst continues. */
        uint8_t *copy = dtl_arena_alloc(s->a, ev->tlv.len ? ev->tlv.len : 1u);
        if (copy == NULL)
            return DTL_ERR_OOM;
        if (ev->tlv.len != 0)
            memcpy(copy, ev->tlv.val, ev->tlv.len);
        it->val = copy;
    }
    return DTL_OK;
}

dtl_err dtl_session_init(dtl_session *s, dtl_arena *a)
{
    if (s == NULL || a == NULL)
        return DTL_ERR_INVAL;

    memset(s, 0, sizeof(*s));
    s->a = a;
    dtl_feed_init(&s->feed, dtl_session_on_item, s);
    return DTL_OK;
}

dtl_err dtl_session_push(dtl_session *s, const uint8_t *data, size_t len)
{
    size_t off = 0;

    if (s == NULL)
        return DTL_ERR_INVAL;

    while (off < len) {
        size_t consumed = 0;
        dtl_err rc = dtl_feed_push(&s->feed, data + off, len - off, &consumed);

        if (rc != DTL_OK) {
            s->framing_errors++;
            return rc;
        }
        if (consumed == 0)
            break; /* feed wants more than this chunk holds */
        off += consumed;

        if (s->pending_count >= DTL_SESSION_BURST) {
            rc = dtl_session_drain(s);
            if (rc != DTL_OK)
                return rc;
        }
    }

    return DTL_OK;
}

dtl_err dtl_session_mark(dtl_session *s)
{
    if (s == NULL)
        return DTL_ERR_INVAL;
    return dtl_session_drain(s);
}

void dtl_session_free(dtl_session *s)
{
    dtl_feed_free(&s->feed);
}
