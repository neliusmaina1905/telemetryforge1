#include "rewrite/tlvedit.h"

#include <string.h>

#include "core/endian.h"

/* TLV header: tag u8 + len u16. */
#define DTL_TLVEDIT_HDR 3u

/*
 * First pass: walk the input and project the output size, so the output buffer
 * is allocated once at the right size. Each kept record contributes its whole
 * framed size; each replaced record contributes header + repl_len; dropped
 * records contribute nothing.
 */
static dtl_err dtl_tlvedit_project(const uint8_t *in, size_t in_len,
                                   dtl_edit_fn rule, void *user, size_t *out_size)
{
    size_t pos = 0;
    size_t total = 0;

    while (pos < in_len) {
        uint8_t tag;
        uint16_t len;
        dtl_edit edit;
        dtl_err rc;

        if (in_len - pos < DTL_TLVEDIT_HDR)
            return DTL_ERR_TRUNCATED;
        tag = in[pos];
        len = dtl_endian_read_u16le(in + pos + 1);
        if ((size_t)len > in_len - pos - DTL_TLVEDIT_HDR)
            return DTL_ERR_TRUNCATED;

        edit.op = DTL_EDIT_KEEP;
        edit.repl = NULL;
        edit.repl_len = 0;
        rc = rule(tag, in + pos + DTL_TLVEDIT_HDR, len, &edit, user);
        if (rc != DTL_OK)
            return rc;

        switch (edit.op) {
        case DTL_EDIT_DROP:
            break;
        case DTL_EDIT_REPLACE:
            total += DTL_TLVEDIT_HDR + edit.repl_len;
            break;
        case DTL_EDIT_KEEP:
        default:
            total += DTL_TLVEDIT_HDR + len;
            break;
        }

        pos += DTL_TLVEDIT_HDR + len;
    }

    *out_size = total;
    return DTL_OK;
}

dtl_err dtl_tlvedit_run(dtl_arena *a, const uint8_t *in, size_t in_len,
                        dtl_edit_fn rule, void *user,
                        uint8_t **out, size_t *out_len)
{
    size_t projected = 0;
    uint8_t *buf;
    size_t pos = 0;
    size_t o = 0;
    dtl_err rc;

    if (a == NULL || rule == NULL || out == NULL || out_len == NULL)
        return DTL_ERR_INVAL;
    if (in == NULL && in_len != 0)
        return DTL_ERR_INVAL;

    /* Pass 1: size the output. */
    rc = dtl_tlvedit_project(in, in_len, rule, user, &projected);
    if (rc != DTL_OK)
        return rc;

    buf = dtl_arena_alloc(a, projected ? projected : 1);
    if (buf == NULL)
        return DTL_ERR_OOM;

    /* Pass 2: walk again, applying the same rule, and emit. */
    while (pos < in_len) {
        uint8_t tag;
        uint16_t len;
        dtl_edit edit;

        /* The projection pass already validated framing, so the header and
         * payload are known to fit; re-read them here. */
        tag = in[pos];
        len = dtl_endian_read_u16le(in + pos + 1);

        edit.op = DTL_EDIT_KEEP;
        edit.repl = NULL;
        edit.repl_len = 0;
        rc = rule(tag, in + pos + DTL_TLVEDIT_HDR, len, &edit, user);
        if (rc != DTL_OK)
            return rc;

        if (edit.op == DTL_EDIT_DROP) {
            pos += DTL_TLVEDIT_HDR + len;
            continue;
        }

        if (edit.op == DTL_EDIT_REPLACE) {
            buf[o] = tag;
            dtl_endian_write_u16le(buf + o + 1, edit.repl_len);
            if (edit.repl_len != 0)
                memcpy(buf + o + DTL_TLVEDIT_HDR, edit.repl, edit.repl_len);
            o += DTL_TLVEDIT_HDR + edit.repl_len;
            /* Advance the input cursor past the record we just rewrote. */
            pos += DTL_TLVEDIT_HDR + edit.repl_len;
        } else {
            buf[o] = tag;
            dtl_endian_write_u16le(buf + o + 1, len);
            if (len != 0)
                memcpy(buf + o + DTL_TLVEDIT_HDR, in + pos + DTL_TLVEDIT_HDR, len);
            o += DTL_TLVEDIT_HDR + len;
            pos += DTL_TLVEDIT_HDR + len;
        }
    }

    *out = buf;
    *out_len = o;
    return DTL_OK;
}
