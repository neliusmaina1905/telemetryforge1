#include "unpack/dict.h"

#include <string.h>

#include "core/buf.h"
#include "core/endian.h"

/* A decoded dictionary entry: a phrase borrowed from the input. */
typedef struct dtl_unpack_entry {
    const uint8_t *phrase;
    uint8_t        len;
} dtl_unpack_entry;

dtl_err dtl_unpack(dtl_arena *a, const uint8_t *in, size_t in_len,
                   uint8_t **out, size_t *out_len)
{
    dtl_buf b;
    uint32_t out_size;
    uint16_t entry_cnt;
    dtl_unpack_entry *entries;
    uint8_t *buf;
    size_t o = 0;
    uint16_t e;
    dtl_err rc;

    if (a == NULL || out == NULL || out_len == NULL)
        return DTL_ERR_INVAL;
    if (in == NULL && in_len != 0)
        return DTL_ERR_INVAL;

    dtl_buf_init(&b, in, in_len);

    /* --- header ---------------------------------------------------------- */
    if ((rc = dtl_buf_read_u32(&b, &out_size)) != DTL_OK)
        return rc;
    if (out_size > DTL_UNPACK_MAX_OUT)
        return DTL_ERR_RANGE;
    if ((rc = dtl_buf_read_u16(&b, &entry_cnt)) != DTL_OK)
        return rc;

    /* --- entry table ----------------------------------------------------- */
    entries = NULL;
    if (entry_cnt != 0) {
        entries = dtl_arena_alloc(a, (size_t)entry_cnt * sizeof(*entries));
        if (entries == NULL)
            return DTL_ERR_OOM;
    }
    for (e = 0; e < entry_cnt; e++) {
        uint8_t plen;
        if ((rc = dtl_buf_read_u8(&b, &plen)) != DTL_OK)
            return rc;
        if ((size_t)plen > dtl_buf_remaining(&b))
            return DTL_ERR_TRUNCATED;
        entries[e].phrase = b.p + b.pos;
        entries[e].len = plen;
        b.pos += plen;
    }

    /* --- allocate the output --------------------------------------------- */
    /* Size the buffer to the dictionary's own footprint (the total phrase
     * bytes), which bounds any expansion of this table and rejects a header
     * that inflates out_size beyond what the entries could ever produce. */
    {
        size_t footprint = 0;
        for (e = 0; e < entry_cnt; e++)
            footprint += entries[e].len;
        buf = dtl_arena_alloc(a, footprint ? footprint : 1);
        if (buf == NULL)
            return DTL_ERR_OOM;
    }

    /* --- expand the token stream ----------------------------------------- */
    while (dtl_buf_remaining(&b) != 0) {
        uint16_t id;
        const dtl_unpack_entry *ent;

        if ((rc = dtl_buf_read_u16(&b, &id)) != DTL_OK)
            return rc; /* trailing odd byte -> TRUNCATED */
        if (id > entry_cnt)
            return DTL_ERR_BADRECORD;

        ent = &entries[id];
        if ((size_t)ent->len > out_size - o)
            return DTL_ERR_RANGE; /* would exceed the promised size */
        if (ent->len != 0)
            memcpy(buf + o, ent->phrase, ent->len);
        o += ent->len;
    }

    /* The expansion must fill exactly the promised size. */
    if (o != out_size)
        return DTL_ERR_RANGE;

    *out = buf;
    *out_len = o;
    return DTL_OK;
}
