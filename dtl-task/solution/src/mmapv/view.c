#include "mmapv/view.h"

#include "core/endian.h"

void dtl_view_init(dtl_view *v, const uint8_t *base, size_t len,
                   dtl_view_refresh_fn refresh, dtl_view_record_fn on_rec,
                   void *user)
{
    v->base = base;
    v->len = len;
    v->refresh = refresh;
    v->on_rec = on_rec;
    v->user = user;
}

dtl_err dtl_view_run(dtl_view *v)
{
    size_t pos = 0;

    if (v == NULL || v->on_rec == NULL)
        return DTL_ERR_INVAL;

    for (;;) {
        size_t avail;
        uint16_t len;
        dtl_err rc;

        /* Give the caller a chance to publish more bytes. */
        if (v->refresh != NULL)
            v->len = v->refresh(v->base, v->len, v->user);

        avail = v->len - pos;
        if (avail < 2u)
            break; /* no more whole length prefixes */

        /*
         * Read the length ONCE into a local. Everything below uses this local,
         * never a re-read of the buffer, so the value the bounds check approves
         * is exactly the value the payload span uses -- even though the buffer
         * is live and may change under us.
         */
        len = dtl_endian_read_u16le(v->base + pos);

        if ((size_t)len > avail - 2u)
            return DTL_ERR_TRUNCATED; /* declared payload runs past the buffer */

        /* Re-publish just before consuming the record so the freshest bytes are
         * handed to the consumer, then take the record's length from the live
         * buffer. */
        if (v->refresh != NULL)
            v->len = v->refresh(v->base, v->len, v->user);
        len = dtl_endian_read_u16le(v->base + pos);

        rc = v->on_rec(v->base + pos + 2u, len, v->user);
        if (rc != DTL_OK)
            return rc;

        pos += 2u + (size_t)len;
    }

    return DTL_OK;
}
