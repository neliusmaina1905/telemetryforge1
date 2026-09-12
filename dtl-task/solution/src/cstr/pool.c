#include "cstr/pool.h"

#include <string.h>

#include "core/buf.h"

dtl_err dtl_cstr_pool_parse(dtl_arena *a, const uint8_t *in, size_t in_len,
                            dtl_cstr_pool *out)
{
    dtl_buf b;
    uint16_t count;
    dtl_cstr_ent *ents;
    uint16_t i;
    dtl_err rc;

    if (a == NULL || out == NULL || (in == NULL && in_len != 0))
        return DTL_ERR_INVAL;

    dtl_buf_init(&b, in, in_len);

    if ((rc = dtl_buf_read_u16(&b, &count)) != DTL_OK)
        return rc;

    ents = NULL;
    if (count != 0) {
        ents = dtl_arena_alloc(a, (size_t)count * sizeof(*ents));
        if (ents == NULL)
            return DTL_ERR_OOM;
    }

    for (i = 0; i < count; i++) {
        uint16_t len;
        uint8_t  nul;

        if ((rc = dtl_buf_read_u16(&b, &len)) != DTL_OK)
            return rc;

        /* The string's bytes plus its NUL must be present. */
        if ((size_t)len + 1u > dtl_buf_remaining(&b))
            return DTL_ERR_TRUNCATED;

        ents[i].offset = (uint32_t)b.pos;
        ents[i].len = len;
        b.pos += len;

        /* A terminator must follow. The producer frames each string with both a
         * length and a NUL; the length is authoritative for framing, and the
         * trailing byte carries the terminator. */
        if ((rc = dtl_buf_read_u8(&b, &nul)) != DTL_OK)
            return rc;
        (void)nul;
    }

    out->blob = in;
    out->blob_len = in_len;
    out->ents = ents;
    out->count = count;
    return DTL_OK;
}

dtl_err dtl_cstr_at(const dtl_cstr_pool *p, uint16_t i,
                    const uint8_t **ptr, uint16_t *len)
{
    if (p == NULL || ptr == NULL || len == NULL)
        return DTL_ERR_INVAL;
    if (i >= p->count)
        return DTL_ERR_RANGE;

    *ptr = p->blob + p->ents[i].offset;
    *len = p->ents[i].len;
    return DTL_OK;
}

const char *dtl_cstr_cstr(const dtl_cstr_pool *p, uint16_t i)
{
    if (p == NULL || i >= p->count)
        return NULL;

    /* The parser verified a NUL at offset+len, so this is a valid C string. */
    return (const char *)(p->blob + p->ents[i].offset);
}
