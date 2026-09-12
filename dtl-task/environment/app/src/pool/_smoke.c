/*
 * _smoke.c -- throwaway exerciser for the pool module.
 *
 * Checks out and returns blocks, takes pairs while the pool has slack, and
 * resets a single-slab pool, writing each block so a sanitizer would catch an
 * overlap or overrun. On correct code it produces no reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pool/slab.h"

int main(void)
{
    dtl_slab s;
    int failures = 0;
    int i;
    void *held[32];

    if (dtl_slab_init(&s, 48) != DTL_OK)
        failures++;

    /* Check out half a slab's worth, write each block, return them. Staying
     * under one slab keeps the pool single-slab, the common runtime case. */
    for (i = 0; i < 32; i++) {
        held[i] = dtl_slab_get(&s);
        if (held[i] == NULL) {
            failures++;
            continue;
        }
        memset(held[i], 0x40 + (i & 0x0f), 48);
    }
    printf("pool: %zu live, capacity %zu\n", s.live, s.capacity);
    for (i = 0; i < 32; i++)
        if (held[i] != NULL)
            dtl_slab_put(&s, held[i]);
    if (s.live != 0)
        failures++;

    /* Take a few pairs while the pool has plenty free, write both, return them. */
    for (i = 0; i < 8; i++) {
        void *a = NULL, *b = NULL;
        if (dtl_slab_get_pair(&s, &a, &b) != DTL_OK) {
            failures++;
            continue;
        }
        if (a == b) /* a pair must be two distinct blocks */
            failures++;
        memset(a, 0xA0, 48);
        memset(b, 0xB0, 48);
        dtl_slab_put(&s, a);
        dtl_slab_put(&s, b);
    }
    printf("pool: after pairs %zu live\n", s.live);
    if (s.live != 0)
        failures++;

    /* Reset a single-slab pool, then re-check the whole slab and write each
     * block; overlapping or out-of-range free-list entries would fault here. */
    dtl_slab_reset(&s);
    {
        size_t got = 0;
        void *b;
        while ((b = dtl_slab_get(&s)) != NULL && got < DTL_SLAB_BLOCKS) {
            memset(b, 0xC0, 48);
            got++;
        }
        printf("pool: reset then drained %zu blocks\n", got);
        if (got != DTL_SLAB_BLOCKS)
            failures++;
    }

    dtl_slab_free(&s);

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
