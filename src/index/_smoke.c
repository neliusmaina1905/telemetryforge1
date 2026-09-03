/*
 * _smoke.c -- throwaway exerciser for the index module.
 *
 * Builds a posting index, iterates each tag with a cursor, random-accesses with
 * seek within range, and merges a second index into one with room to spare.
 * On correct code it produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/arena.h"
#include "index/cursor.h"

int main(void)
{
    dtl_arena a;
    dtl_index ix;
    dtl_index other;
    int failures = 0;
    int i;

    dtl_arena_init(&a, 128 * 1024);
    if (dtl_index_init(&ix, &a) != DTL_OK)
        failures++;

    /* 200 postings across four tags -> the vector grows to 256 capacity. */
    for (i = 0; i < 200; i++) {
        dtl_posting p;
        p.record_index = (uint32_t)i;
        p.section_index = (uint16_t)(i % 5);
        p.flags = 0;
        if (dtl_index_append(&ix, (uint8_t)(i % 4), p) != DTL_OK)
            failures++;
    }
    printf("index: %zu postings\n", ix.count);

    /* Iterate every tag with a cursor and count what comes back. */
    {
        int tag;
        size_t total = 0;
        for (tag = 0; tag < 4; tag++) {
            dtl_cursor c;
            dtl_posting o;
            if (dtl_cursor_open(&c, &ix, (uint8_t)tag) != DTL_OK) {
                failures++;
                continue;
            }
            while (dtl_cursor_next(&c, &o) == DTL_OK)
                total++;
            if (!dtl_cursor_valid(&c)) /* no appends happened; must stay valid */
                failures++;
        }
        printf("index: cursor total=%zu\n", total);
        if (total != 200)
            failures++;
    }

    /* Seek within range on tag 0 (50 postings: indices 0..49). */
    {
        dtl_cursor c;
        dtl_posting o;
        dtl_cursor_open(&c, &ix, 0);
        if (dtl_cursor_seek(&c, 10, &o) != DTL_OK) /* comfortably within the run */
            failures++;
        if (dtl_cursor_seek(&c, 500, &o) != DTL_ERR_RANGE) /* far past: rejected */
            failures++;
    }

    /* Merge a small second index into ix, which has capacity to spare. */
    if (dtl_index_init(&other, &a) != DTL_OK)
        failures++;
    for (i = 0; i < 40; i++) {
        dtl_posting p;
        p.record_index = (uint32_t)(1000 + i);
        p.section_index = 0;
        p.flags = 1;
        dtl_index_append(&other, (uint8_t)(i % 4), p);
    }
    if (dtl_index_merge(&ix, &other) != DTL_OK)
        failures++;
    printf("index: after merge %zu postings (cap %zu)\n", ix.count, ix.cap);
    if (ix.count != 240)
        failures++;

    /* Re-iterate to confirm the merged runs are still well formed. */
    {
        int tag;
        size_t total = 0;
        for (tag = 0; tag < 4; tag++) {
            dtl_cursor c;
            dtl_posting o;
            dtl_cursor_open(&c, &ix, (uint8_t)tag);
            while (dtl_cursor_next(&c, &o) == DTL_OK)
                total++;
        }
        if (total != 240)
            failures++;
    }

    dtl_index_free(&other);
    dtl_index_free(&ix);
    dtl_arena_free(&a);

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
