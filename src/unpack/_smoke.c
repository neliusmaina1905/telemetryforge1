/*
 * _smoke.c -- throwaway exerciser for unpack/dict.
 *
 * Packs a small dictionary and a token stream that uses each entry exactly once
 * (so the promised output size equals the dictionary footprint), then expands
 * it and checks the bytes. On correct code it produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/arena.h"
#include "unpack/dict.h"

int main(void)
{
    dtl_arena a;
    int failures = 0;
    uint8_t in[64];
    size_t il = 0;
    uint8_t *out = NULL;
    size_t ol = 0;

    /* Three phrases: "AB"(2), "CDE"(3), "F"(1). Footprint = 6. Tokens 0,1,2 each
     * once -> out_size 6 == footprint, and every id < entry_cnt. */
    const char *ph[3] = { "AB", "CDE", "F" };
    uint8_t plen[3] = { 2, 3, 1 };
    uint32_t out_size = 6;
    uint16_t ecnt = 3;
    int i;

    in[il++] = (uint8_t)(out_size & 0xff);
    in[il++] = (uint8_t)((out_size >> 8) & 0xff);
    in[il++] = (uint8_t)((out_size >> 16) & 0xff);
    in[il++] = (uint8_t)((out_size >> 24) & 0xff);
    in[il++] = (uint8_t)(ecnt & 0xff);
    in[il++] = (uint8_t)((ecnt >> 8) & 0xff);
    for (i = 0; i < 3; i++) {
        in[il++] = plen[i];
        memcpy(in + il, ph[i], plen[i]);
        il += plen[i];
    }
    /* tokens 0, 1, 2 */
    for (i = 0; i < 3; i++) { in[il++] = (uint8_t)i; in[il++] = 0; }

    dtl_arena_init(&a, 64 * 1024);
    if (dtl_unpack(&a, in, il, &out, &ol) != DTL_OK)
        failures++;

    if (ol != 6 || memcmp(out, "ABCDEF", 6) != 0)
        failures++;
    printf("unpack: expanded %zu bytes\n", ol);

    dtl_arena_free(&a);
    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
