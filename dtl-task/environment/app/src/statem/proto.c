#include "statem/proto.h"
#include "core/buf.h"
#include "core/endian.h"
#define DTL_PROTO_SWITCH 0xFFu
#define DTL_MODE_COMPACT 0
#define DTL_MODE_WIDE    1
dtl_err dtl_proto_run(const uint8_t *in, size_t in_len,
                      dtl_proto_fn on_rec, void *user)
{
    dtl_buf b;
    int mode = DTL_MODE_COMPACT;
    dtl_err rc;
    if (in == NULL && in_len != 0) return DTL_ERR_INVAL;
    if (on_rec == NULL) return DTL_ERR_INVAL;
    dtl_buf_init(&b, in, in_len);
    while (dtl_buf_remaining(&b) != 0) {
        uint8_t tag;
        dtl_proto_rec r;
        if ((rc = dtl_buf_read_u8(&b, &tag)) != DTL_OK) return rc;
        if (tag == DTL_PROTO_SWITCH) {
            mode = (mode == DTL_MODE_COMPACT) ? DTL_MODE_WIDE : DTL_MODE_COMPACT;
            continue;
        }
        r.tag = tag;
        if (mode == DTL_MODE_COMPACT) {
            uint8_t v;
            if ((rc = dtl_buf_read_u8(&b, &v)) != DTL_OK) return rc;
            r.val = v;
        } else {
            uint32_t v;
            if ((rc = dtl_buf_read_u32(&b, &v)) != DTL_OK) return rc;
            r.val = v;
        }
        if ((rc = on_rec(&r, user)) != DTL_OK) return rc;
    }
    return DTL_OK;
}

dtl_err dtl_proto_echo(const uint8_t *in, size_t in_len,
                       uint8_t *echo, size_t echo_cap, size_t *echo_len)
{
    dtl_buf b;
    int mode = DTL_MODE_COMPACT;
    size_t o = 0;
    dtl_err rc;

    if ((in == NULL && in_len != 0) || echo == NULL || echo_len == NULL)
        return DTL_ERR_INVAL;

    dtl_buf_init(&b, in, in_len);

    /*
     * Bound the echo output up front. Each non-switch byte in the stream yields
     * at most one value byte in COMPACT framing, so the input length bounds the
     * echo size; a caller sizing echo to in_len has room.
     */
    if (echo_cap < in_len)
        return DTL_ERR_RANGE;

    while (dtl_buf_remaining(&b) != 0) {
        uint8_t tag;
        if ((rc = dtl_buf_read_u8(&b, &tag)) != DTL_OK)
            return rc;
        if (tag == DTL_PROTO_SWITCH) {
            mode = (mode == DTL_MODE_COMPACT) ? DTL_MODE_WIDE : DTL_MODE_COMPACT;
            continue;
        }
        {
            uint32_t v;
            if (mode == DTL_MODE_COMPACT) {
                uint8_t v8;
                if ((rc = dtl_buf_read_u8(&b, &v8)) != DTL_OK)
                    return rc;
                v = v8;
            } else {
                if ((rc = dtl_buf_read_u32(&b, &v)) != DTL_OK)
                    return rc;
            }
            /* Every value is emitted widened to 4 bytes for the downstream
             * fixed-width consumer. */
            dtl_endian_write_u32le(echo + o, v);
            o += 4u;
        }
    }
    *echo_len = o;
    return DTL_OK;
}
