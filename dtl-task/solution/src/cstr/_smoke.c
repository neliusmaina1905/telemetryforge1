/*
 * _smoke.c -- throwaway exerciser for cstr/pool.
 *
 * Parses a well-formed pool (each string length-prefixed and NUL-terminated
 * ) and reads every string both as a
 * (ptr,len) view and as a C string. On correct code it produces no sanitizer
 * reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/arena.h"
#include "cstr/pool.h"

int main(void)
{
    dtl_arena a;
    dtl_cstr_pool p;
    int failures = 0;
    uint8_t in[64];
    size_t il = 0;
    uint16_t i;

    /* Three strings: "alpha", "", "gamma" -- each len, bytes, NUL. */
    const char *strs[3] = { "alpha", "", "gamma" };
    uint16_t lens[3] = { 5, 0, 5 };

    in[il++] = 3; in[il++] = 0; /* count = 3 */
    for (i = 0; i < 3; i++) {
        in[il++] = (uint8_t)(lens[i] & 0xff);
        in[il++] = (uint8_t)((lens[i] >> 8) & 0xff);
        memcpy(in + il, strs[i], lens[i]);
        il += lens[i];
        in[il++] = 0; /* NUL at exactly the declared length */
    }

    dtl_arena_init(&a, 64 * 1024);
    if (dtl_cstr_pool_parse(&a, in, il, &p) != DTL_OK)
        failures++;
    if (p.count != 3)
        failures++;

    for (i = 0; i < 3; i++) {
        const uint8_t *ptr;
        uint16_t len;
        const char *cs;

        if (dtl_cstr_at(&p, i, &ptr, &len) != DTL_OK || len != lens[i])
            failures++;
        if (len != 0 && memcmp(ptr, strs[i], len) != 0)
            failures++;

        cs = dtl_cstr_cstr(&p, i);
        if (cs == NULL || strlen(cs) != lens[i] || strcmp(cs, strs[i]) != 0)
            failures++;
    }

    printf("cstr: %u strings parsed\n", p.count);
    dtl_arena_free(&a);

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
