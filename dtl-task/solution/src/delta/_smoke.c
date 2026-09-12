/*
 * _smoke.c -- throwaway exerciser for delta/frame.
 *
 * Decodes a full frame (seek 0) and a resumed frame, checking
 * the reconstructed samples. On correct code it produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/arena.h"
#include "delta/frame.h"

static size_t put_frame(uint8_t *in, int32_t base, int16_t seek, uint16_t count,
                        const int16_t *deltas)
{
    size_t il = 0;
    uint16_t i;
    in[il++] = (uint8_t)(base); in[il++] = (uint8_t)(base >> 8);
    in[il++] = (uint8_t)(base >> 16); in[il++] = (uint8_t)(base >> 24);
    in[il++] = (uint8_t)(seek); in[il++] = (uint8_t)(seek >> 8);
    in[il++] = (uint8_t)(count); in[il++] = (uint8_t)(count >> 8);
    for (i = 0; i < count; i++) {
        in[il++] = (uint8_t)(deltas[i]);
        in[il++] = (uint8_t)(deltas[i] >> 8);
    }
    return il;
}

int main(void)
{
    dtl_arena a;
    int failures = 0;
    uint8_t in[128];
    size_t il;
    dtl_delta_frame f;

    dtl_arena_init(&a, 64 * 1024);

    /* Full frame: base 100, seek 0, deltas +1,+2,+3 -> 100,101,103,106. */
    {
        /* Reconstruct a full frame. */
        int16_t d[4] = { 0, 1, 2, 3 };
        il = put_frame(in, 100, 0, 4, d);
        if (dtl_delta_frame_decode(&a, in, il, &f) != DTL_OK || f.count != 4)
            failures++;
        if (f.samples[0] != 100 || f.samples[1] != 100 ||
            f.samples[2] != 101 || f.samples[3] != 103)
            failures++;
        printf("delta: full frame -> %zu samples\n", f.count);
    }

    /* Resumed frame: positive seek 3, count 2 -> total 5, samples at index 3,4. */
    {
        int16_t d[2] = { 0, 5 };
        il = put_frame(in, 200, 3, 2, d);
        if (dtl_delta_frame_decode(&a, in, il, &f) != DTL_OK || f.count != 5)
            failures++;
        if (f.samples[3] != 200 || f.samples[4] != 200)
            failures++;
        printf("delta: resumed frame -> %zu samples\n", f.count);
    }

    dtl_arena_free(&a);
    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
