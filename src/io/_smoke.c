/*
 * _smoke.c -- throwaway exerciser for the io/journal.
 *
 * Appends entries, replays them (with a non-appending callback), checkpoints,
 * appends more, and truncates back. Entry sizes are chosen so the backing
 * buffer is sized generously up front, matching steady staging use. On correct
 * code it produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "io/journal.h"

struct replay_ctx {
    size_t entries;
    size_t bytes;
};

/* A read-only replay callback: it never appends, which is the ordinary use. */
static dtl_err on_entry(uint8_t tag, const uint8_t *data, size_t len,
                        void *user)
{
    struct replay_ctx *c = user;
    volatile uint8_t acc = tag;
    size_t i;
    for (i = 0; i < len; i++)
        acc ^= data[i];
    (void)acc;
    c->entries++;
    c->bytes += len;
    return DTL_OK;
}

int main(void)
{
    dtl_journal j;
    int failures = 0;
    int i;
    uint8_t rec[128];

    dtl_journal_init(&j);
    for (i = 0; i < 128; i++)
        rec[i] = (uint8_t)(i * 3 + 7);

    /* Append 20 entries of the same size. Because a growth doubles capacity,
     * after the first few the buffer comfortably holds the rest. */
    for (i = 0; i < 20; i++) {
        if (dtl_journal_append(&j, (uint8_t)(i & 0xff), rec, 128) != DTL_OK)
            failures++;
    }
    printf("journal: %zu entries, %zu bytes used\n", j.count, j.used);

    /* Replay them read-only and check the totals. */
    {
        struct replay_ctx c = { 0, 0 };
        if (dtl_journal_replay(&j, on_entry, &c) != DTL_OK)
            failures++;
        if (c.entries != 20 || c.bytes != 20u * 128u)
            failures++;
        printf("journal: replayed %zu entries / %zu bytes\n", c.entries,
               c.bytes);
    }

    /* Checkpoint, append 10 more, then truncate back to the checkpoint. */
    dtl_journal_checkpoint(&j);
    for (i = 0; i < 10; i++)
        dtl_journal_append(&j, 0xF0, rec, 128);
    if (j.count != 30)
        failures++;
    dtl_journal_truncate(&j);
    if (j.count != 20)
        failures++;
    printf("journal: after truncate %zu entries\n", j.count);

    /* Replay again: only the 20 pre-checkpoint entries remain, all valid. */
    {
        struct replay_ctx c = { 0, 0 };
        if (dtl_journal_replay(&j, on_entry, &c) != DTL_OK)
            failures++;
        if (c.entries != 20)
            failures++;
    }

    /* Append after truncate reuses the freed tail; totals stay consistent. */
    for (i = 0; i < 5; i++)
        dtl_journal_append(&j, 0x0A, rec, 128);
    if (j.count != 25)
        failures++;

    dtl_journal_free(&j);

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
