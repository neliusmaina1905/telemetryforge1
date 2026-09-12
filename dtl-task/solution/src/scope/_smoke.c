/*
 * _smoke.c -- throwaway exerciser for scope/spans.
 *
 * Splits a delimited line, normalizes away padding, and reads the resulting
 * field spans -- reading each field. Also
 * re-splits on a second line to exercise buffer reuse. On correct code it
 * produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/arena.h"
#include "scope/spans.h"

int main(void)
{
    dtl_arena a;
    dtl_spanner s;
    int failures = 0;

    dtl_arena_init(&a, 64 * 1024);
    dtl_spanner_init(&s, &a);

    /* Fixed-width-ish line: fields padded with spaces, delimited by ','. */
    {
        const char *line = "aa  ,bb ,cccccc";
        if (dtl_spanner_split(&s, (const uint8_t *)line, strlen(line), ',') != DTL_OK)
            failures++;
        if (dtl_spanner_count(&s) != 3)
            failures++;

        dtl_spanner_normalize(&s, ' ');

        {
            dtl_span f0 = dtl_spanner_at(&s, 0);
            dtl_span f1 = dtl_spanner_at(&s, 1);
            dtl_span f2 = dtl_spanner_at(&s, 2);
            if (f0.len != 2 || memcmp(f0.p, "aa", 2) != 0) failures++;
            if (f1.len != 2 || memcmp(f1.p, "bb", 2) != 0) failures++;
            if (f2.len != 6 || memcmp(f2.p, "cccccc", 6) != 0) failures++;
        }
        printf("scope: line1 -> %zu fields normalized\n", dtl_spanner_count(&s));
    }

    /* Re-split on a second line: the working buffer is reused, previous spans
     * are done with. Read the new spans. */
    {
        const char *line = "x,yy,zzz";
        size_t i, cnt;
        if (dtl_spanner_split(&s, (const uint8_t *)line, strlen(line), ',') != DTL_OK)
            failures++;
        cnt = dtl_spanner_count(&s);
        if (cnt != 3)
            failures++;
        for (i = 0; i < cnt; i++) {
            dtl_span sp = dtl_spanner_at(&s, i);
            volatile uint8_t c = 0;
            uint32_t k;
            for (k = 0; k < sp.len; k++)
                c ^= sp.p[k];
            (void)c;
        }
        printf("scope: line2 -> %zu fields\n", cnt);
    }

    dtl_spanner_free(&s);
    dtl_arena_free(&a);

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
