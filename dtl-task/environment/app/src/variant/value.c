#include "variant/value.h"

#include <string.h>

#include "core/buf.h"
#include "core/endian.h"

dtl_err dtl_value_decode(const uint8_t *in, size_t in_len, size_t *pos,
                         const dtl_blob *blobs, size_t nblobs, dtl_value *out)
{
    dtl_buf b;
    uint8_t tag;
    dtl_err rc;

    if (in == NULL || pos == NULL || out == NULL || *pos > in_len)
        return DTL_ERR_INVAL;

    dtl_buf_init(&b, in, in_len);
    b.pos = *pos;

    if ((rc = dtl_buf_read_u8(&b, &tag)) != DTL_OK)
        return rc;

    switch (tag) {
    case DTL_VALUE_INT: {
        uint64_t bits;
        if ((rc = dtl_buf_read_u64(&b, &bits)) != DTL_OK)
            return rc;
        out->kind = DTL_VALUE_INT;
        out->u.i = (int64_t)bits;
        break;
    }
    case DTL_VALUE_FLT: {
        uint64_t bits;
        if ((rc = dtl_buf_read_u64(&b, &bits)) != DTL_OK)
            return rc;
        out->kind = DTL_VALUE_FLT;
        memcpy(&out->u.f, &bits, sizeof out->u.f);
        break;
    }
    case DTL_VALUE_BYTES: {
        uint16_t n;
        if ((rc = dtl_buf_read_u16(&b, &n)) != DTL_OK)
            return rc;
        if ((size_t)n > dtl_buf_remaining(&b))
            return DTL_ERR_TRUNCATED;
        out->u.bytes.p = b.p + b.pos;
        out->u.bytes.n = n;
        /* An empty byte string is an empty reference. */
        out->kind = (n == 0) ? DTL_VALUE_REF : DTL_VALUE_BYTES;
        b.pos += n;
        break;
    }
    case DTL_VALUE_REF: {
        uint16_t idx;
        if ((rc = dtl_buf_read_u16(&b, &idx)) != DTL_OK)
            return rc;
        if ((size_t)idx >= nblobs)
            return DTL_ERR_BADRECORD; /* index out of range */
        out->kind = DTL_VALUE_REF;
        out->u.ref = &blobs[idx];
        break;
    }
    default:
        return DTL_ERR_BADRECORD; /* unknown tag */
    }

    *pos = b.pos;
    return DTL_OK;
}

dtl_err dtl_value_as_bytes(const dtl_value *v, const uint8_t **p, size_t *n)
{
    if (v == NULL || p == NULL || n == NULL)
        return DTL_ERR_INVAL;

    switch (v->kind) {
    case DTL_VALUE_INT:
        *p = (const uint8_t *)&v->u.i;
        *n = sizeof v->u.i;
        return DTL_OK;
    case DTL_VALUE_FLT:
        *p = (const uint8_t *)&v->u.f;
        *n = sizeof v->u.f;
        return DTL_OK;
    case DTL_VALUE_BYTES:
        *p = v->u.bytes.p;
        *n = v->u.bytes.n;
        return DTL_OK;
    case DTL_VALUE_REF:
        *p = v->u.ref->data;
        *n = v->u.ref->len;
        return DTL_OK;
    default:
        return DTL_ERR_INVAL;
    }
}
