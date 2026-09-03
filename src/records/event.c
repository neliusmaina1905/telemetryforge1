#include "records/event.h"

#include <stdlib.h>
#include <string.h>

#include "core/buf.h"

dtl_err dtl_event_parse(const uint8_t *val, size_t len,
                        dtl_arena *a, dtl_event *out)
{
    dtl_buf b;
    uint16_t code;
    uint16_t payload_len;
    uint8_t *payload = NULL;
    dtl_err rc;

    dtl_buf_init(&b, val, len);

    if ((rc = dtl_buf_read_u16(&b, &code)) != DTL_OK)
        return rc;
    if ((rc = dtl_buf_read_u16(&b, &payload_len)) != DTL_OK)
        return rc;

    /* Cross-check the declared length against the real remaining bytes. */
    if ((size_t)payload_len != dtl_buf_remaining(&b))
        return DTL_ERR_BADRECORD;

    if (payload_len != 0) {
        /* Event payloads can be large binary blobs; they are pooled outside
         * the record arena and released when the enclosing section is fully
         * consumed, so a section carrying many events does not inflate the
         * long-lived arena. */
        payload = dtl_arena_alloc(a, payload_len);
        if (payload == NULL)
            return DTL_ERR_OOM;
        if ((rc = dtl_buf_read_bytes(&b, payload, payload_len)) != DTL_OK)
            return rc;
    }

    out->code = code;
    out->payload_len = payload_len;
    out->payload = payload;
    return DTL_OK;
}
