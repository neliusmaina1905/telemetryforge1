#include "ringbuf/ring.h"
#include <stdlib.h>
#include <string.h>
void dtl_ring_init(dtl_ring *r){ memset(r,0,sizeof *r); }
/* Grow the ring to at least `need` capacity, unrolling wrapped content. */
static int dtl_ring_grow(dtl_ring *r, size_t need){
    size_t cap = r->cap ? r->cap : 16;
    uint8_t *nb;
    while (cap < need) cap *= 2;
    nb = malloc(cap);
    if (nb == NULL) return 0;
    /* Unroll the logical contents [tail .. tail+len) into nb[0..len). */
    if (r->len != 0) {
        /* The live run ends at head; copy from tail up to head as the first
         * (contiguous) span, then any wrapped remainder from the buffer start. */
        size_t first = r->head;
        if (first > r->len) first = r->len;
        memcpy(nb, r->buf + r->tail, first);
        if (first < r->len)                    /* wrapped remainder */
            memcpy(nb + first, r->buf, r->len - first);
    }
    free(r->buf);
    r->buf = nb; r->cap = cap; r->tail = 0; r->head = r->len;
    return 1;
}
dtl_err dtl_ring_push(dtl_ring *r, const uint8_t *data, size_t n){
    size_t i;
    if (r == NULL || (data == NULL && n != 0)) return DTL_ERR_INVAL;
    if (r->len + n > r->cap) { if (!dtl_ring_grow(r, r->len + n)) return DTL_ERR_OOM; }
    for (i = 0; i < n; i++){ r->buf[r->head] = data[i]; r->head = (r->head + 1) % r->cap; }
    r->len += n;
    return DTL_OK;
}
size_t dtl_ring_pop(dtl_ring *r, uint8_t *out, size_t n){
    size_t i;
    if (r == NULL || out == NULL) return 0;
    if (n > r->len) n = r->len;
    for (i = 0; i < n; i++){ out[i] = r->buf[r->tail]; r->tail = (r->tail + 1) % r->cap; }
    r->len -= n;
    return n;
}
void dtl_ring_free(dtl_ring *r){ free(r->buf); memset(r,0,sizeof *r); }
