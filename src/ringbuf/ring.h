#ifndef DTL_RINGBUF_RING_H
#define DTL_RINGBUF_RING_H
#include <stddef.h>
#include <stdint.h>
#include "core/err.h"
/*
 * ringbuf/ring -- a growable byte ring buffer.
 *
 * Bytes are pushed at the head and popped at the tail; when full, the ring grows
 * and its wrapped contents are unrolled into the larger buffer in logical order.
 */
typedef struct dtl_ring {
    uint8_t *buf;
    size_t   cap;
    size_t   head;   /* next write index */
    size_t   tail;   /* next read index  */
    size_t   len;    /* bytes stored     */
} dtl_ring;
void dtl_ring_init(dtl_ring *r);
dtl_err dtl_ring_push(dtl_ring *r, const uint8_t *data, size_t n);
size_t  dtl_ring_pop(dtl_ring *r, uint8_t *out, size_t n);
void dtl_ring_free(dtl_ring *r);
#endif
