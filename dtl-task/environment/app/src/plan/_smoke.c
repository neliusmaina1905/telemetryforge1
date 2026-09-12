/*
 * _smoke.c -- throwaway exerciser for plan/compact.
 *
 * Compacts a buffer of contiguous segments (some marked dead) and checks the
 * live bytes land contiguously at the front. Segments are back-to-back, the
 * normal layout of a decoded section. On correct code it produces no sanitizer
 * reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/arena.h"
#include "plan/compact.h"

int main(void)
{
    dtl_arena a;
    int failures = 0;
    uint8_t buf[256];
    dtl_segment seg[6];
    uint32_t off = 0;
    int i;
    dtl_compact_plan pl;

    /* Six contiguous segments (offset[i+1] == offset[i] + len[i]); mark 1,3,4
     * dead. Contiguity means each live segment's extent equals its length. */
    uint32_t lens[6] = { 10, 20, 15, 8, 12, 30 };
    uint8_t dead[6]  = {  0,  1,  0, 1,  1,  0 };

    for (i = 0; i < 6; i++) {
        seg[i].offset = off;
        seg[i].len = lens[i];
        seg[i].dead = dead[i];
        memset(buf + off, 0x40 + i, lens[i]);
        off += lens[i];
    }

    dtl_arena_init(&a, 64 * 1024);
    if (dtl_compact_plan_build(&a, seg, 6, &pl) != DTL_OK)
        failures++;

    /* Live = segments 0,2,5 -> 10 + 15 + 30 = 55 bytes. */
    if (pl.live_bytes != 55)
        failures++;

    if (dtl_compact_execute(&pl, buf, off) != DTL_OK)
        failures++;

    /* After compaction the front 55 bytes are seg0 || seg2 || seg5. */
    {
        int ok = 1;
        for (i = 0; i < 10; i++) if (buf[i] != 0x40) ok = 0;      /* seg0 */
        for (i = 10; i < 25; i++) if (buf[i] != 0x42) ok = 0;     /* seg2 */
        for (i = 25; i < 55; i++) if (buf[i] != 0x45) ok = 0;     /* seg5 */
        if (!ok) failures++;
        printf("plan: compacted to %zu live bytes\n", pl.live_bytes);
    }

    dtl_arena_free(&a);
    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
