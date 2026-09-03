#ifndef DTL_VARIANT_VALUE_H
#define DTL_VARIANT_VALUE_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"

/*
 * variant/value -- a self-describing tagged value stream.
 *
 * Config and event payloads sometimes carry heterogeneous values: an integer
 * here, a float there, a byte string, or a reference into a side table of
 * interned blobs. Each value on the wire is a type tag followed by that type's
 * encoding, and this module decodes a stream of them into a tagged union the
 * caller can walk.
 *
 * Wire encoding of one value:
 *
 *   tag u8
 *     0x01 INT    -> i64 little-endian (8 bytes)
 *     0x02 FLT    -> f64 little-endian (8 bytes)
 *     0x03 BYTES  -> len u16, then len bytes (borrowed from the input)
 *     0x04 REF    -> idx u16, an index into the caller-provided blob table
 *
 * A decoded value's active union member is the one named by its tag; reading any
 * other member is undefined, so every consumer switches on the tag first.
 */

typedef enum dtl_value_kind {
    DTL_VALUE_INT   = 0x01,
    DTL_VALUE_FLT   = 0x02,
    DTL_VALUE_BYTES = 0x03,
    DTL_VALUE_REF   = 0x04
} dtl_value_kind;

/* A resolved blob for REF values: the decoder maps an index to one of these. */
typedef struct dtl_blob {
    const uint8_t *data;
    uint16_t       len;
} dtl_blob;

typedef struct dtl_value {
    uint8_t kind;                 /* one of dtl_value_kind                    */
    union {
        int64_t     i;            /* INT                                      */
        double      f;            /* FLT                                      */
        struct {                  /* BYTES: borrowed from the input           */
            const uint8_t *p;
            uint16_t       n;
        } bytes;
        const dtl_blob *ref;      /* REF: resolved blob from the table        */
    } u;
} dtl_value;

/*
 * dtl_value_decode -- decode one value from in[0..in_len) at *pos, advancing
 * *pos past it. REF values are resolved against the blob table (blobs[0..nblobs))
 * so out->u.ref points at the referenced blob. Returns DTL_ERR_TRUNCATED,
 * DTL_ERR_BADRECORD (unknown tag or REF index out of range), or DTL_OK.
 */
dtl_err dtl_value_decode(const uint8_t *in, size_t in_len, size_t *pos,
                         const dtl_blob *blobs, size_t nblobs, dtl_value *out);

/*
 * dtl_value_as_bytes -- view any value as raw bytes for hashing/printing:
 * INT/FLT expose their 8 scalar bytes, BYTES its payload, REF its blob. Sets
 * *p and *n. Returns DTL_OK, or DTL_ERR_INVAL for an unknown kind.
 */
dtl_err dtl_value_as_bytes(const dtl_value *v, const uint8_t **p, size_t *n);

#endif /* DTL_VARIANT_VALUE_H */
