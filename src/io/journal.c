#include "io/journal.h"

#include <stdlib.h>
#include <string.h>

void dtl_journal_init(dtl_journal *j)
{
    memset(j, 0, sizeof(*j));
}

/* Grow the backing buffer to hold at least `need` total bytes. */
static int dtl_journal_reserve_bytes(dtl_journal *j, size_t need)
{
    size_t cap;
    uint8_t *grown;

    if (j->cap >= need)
        return 1;

    cap = j->cap ? j->cap : 256u;
    while (cap < need)
        cap *= 2u;

    grown = realloc(j->buf, cap);
    if (grown == NULL)
        return 0;
    j->buf = grown;
    j->cap = cap;
    return 1;
}

/* Grow the entry array to hold at least one more entry. */
static int dtl_journal_reserve_entry(dtl_journal *j)
{
    size_t cap;
    dtl_journal_entry *grown;

    if (j->count < j->ent_cap)
        return 1;

    cap = j->ent_cap ? j->ent_cap * 2u : 32u;
    grown = realloc(j->entries, cap * sizeof(*grown));
    if (grown == NULL)
        return 0;
    j->entries = grown;
    j->ent_cap = cap;
    return 1;
}

dtl_err dtl_journal_append(dtl_journal *j, uint8_t tag,
                           const uint8_t *data, size_t len)
{
    dtl_journal_entry *e;

    if (j == NULL || (data == NULL && len != 0))
        return DTL_ERR_INVAL;

    if (!dtl_journal_reserve_bytes(j, j->used + len))
        return DTL_ERR_OOM;
    if (!dtl_journal_reserve_entry(j))
        return DTL_ERR_OOM;

    if (len != 0)
        memcpy(j->buf + j->used, data, len);

    e = &j->entries[j->count++];
    e->offset = (uint32_t)j->used;
    e->len = (uint32_t)len;
    e->tag = tag;

    j->used += len;
    return DTL_OK;
}

dtl_err dtl_journal_replay(const dtl_journal *j, dtl_journal_fn fn, void *user)
{
    size_t i;

    if (j == NULL || fn == NULL)
        return DTL_ERR_INVAL;

    {
        /* Resolve entry bytes against the buffer base. */
        uint8_t *base = j->buf;
        for (i = 0; i < j->count; i++) {
            const dtl_journal_entry *e = &j->entries[i];
            dtl_err rc = fn(e->tag, base + e->offset, e->len, user);
            if (rc != DTL_OK)
                return rc;
        }
    }
    return DTL_OK;
}

void dtl_journal_checkpoint(dtl_journal *j)
{
    if (j == NULL)
        return;
    j->checkpoint = j->count;
}

void dtl_journal_truncate(dtl_journal *j)
{
    if (j == NULL)
        return;
    if (j->checkpoint >= j->count)
        return; /* nothing appended since the checkpoint */

    /* Rewind the buffer to the first dropped entry's start, then drop the
     * entries. The backing buffer keeps its capacity for reuse. */
    j->used = j->entries[j->checkpoint].offset;
    j->count = j->checkpoint;
}

void dtl_journal_free(dtl_journal *j)
{
    if (j == NULL)
        return;
    free(j->buf);
    free(j->entries);
    memset(j, 0, sizeof(*j));
}
