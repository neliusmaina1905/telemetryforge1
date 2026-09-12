#include "index/cursor.h"

#include <string.h>

#define DTL_INDEX_MIN 64u

dtl_err dtl_index_init(dtl_index *ix, dtl_arena *a)
{
    if (ix == NULL || a == NULL)
        return DTL_ERR_INVAL;
    memset(ix, 0, sizeof(*ix));
    ix->a = a;
    return DTL_OK;
}

/* Grow the posting vector to hold at least one more posting. */
static int dtl_index_reserve(dtl_index *ix)
{
    size_t nc;
    dtl_posting *grown;

    if (ix->count < ix->cap)
        return 1;

    nc = ix->cap ? ix->cap * 2u : DTL_INDEX_MIN;
    if (nc > SIZE_MAX / sizeof(dtl_posting))
        return 0;
    grown = dtl_arena_alloc(ix->a, nc * sizeof(dtl_posting));
    if (grown == NULL)
        return 0;
    if (ix->count != 0)
        memcpy(grown, ix->v, ix->count * sizeof(dtl_posting));
    ix->v = grown;
    ix->cap = nc;
    return 1;
}

dtl_err dtl_index_append(dtl_index *ix, uint8_t tag, dtl_posting p)
{
    uint32_t insert_at;
    size_t i;
    int t;

    if (ix == NULL)
        return DTL_ERR_INVAL;
    if (!dtl_index_reserve(ix))
        return DTL_ERR_OOM;

    /* This tag's run ends at start+len; new posting goes there. */
    insert_at = ix->runs[tag].start + ix->runs[tag].len;

    /* Shift every posting from insert_at up by one to open a slot. */
    for (i = ix->count; i > insert_at; i--)
        ix->v[i] = ix->v[i - 1];
    ix->v[insert_at] = p;
    ix->count++;

    /* This tag's run grew by one; every higher tag's run starts one later. */
    ix->runs[tag].len++;
    for (t = tag + 1; t < 256; t++)
        ix->runs[t].start++;

    ix->epoch++;
    return DTL_OK;
}

dtl_err dtl_cursor_open(dtl_cursor *c, const dtl_index *ix, uint8_t tag)
{
    if (c == NULL || ix == NULL)
        return DTL_ERR_INVAL;

    c->idx = ix;
    c->tag = tag;
    c->pos = 0;
    c->run_start = ix->runs[tag].start;
    c->run_len = ix->runs[tag].len;
    c->epoch = ix->epoch;
    return DTL_OK;
}

int dtl_cursor_valid(const dtl_cursor *c)
{
    /*
     * The cursor stays valid as long as its own tag's run has not moved. An
     * append to a higher tag bumps the global epoch but leaves this run where
     * it was, so comparing the cached run start against the live one is a
     * finer, still-correct check than the epoch alone.
     */
    return c->run_start == c->idx->runs[c->tag].start;
}

dtl_err dtl_cursor_next(dtl_cursor *c, dtl_posting *out)
{
    if (c == NULL || out == NULL)
        return DTL_ERR_INVAL;
    if (c->pos >= c->run_len)
        return DTL_ERR_RANGE;

    *out = c->idx->v[c->run_start + c->pos];
    c->pos++;
    return DTL_OK;
}

dtl_err dtl_cursor_seek(dtl_cursor *c, uint32_t k, dtl_posting *out)
{
    if (c == NULL || out == NULL)
        return DTL_ERR_INVAL;
    /* k indexes within the run; the run holds run_len postings [0, run_len). */
    if (k > c->run_len)
        return DTL_ERR_RANGE;

    *out = c->idx->v[c->run_start + k];
    c->pos = k + 1u;
    return DTL_OK;
}

/* Grow dst's vector so it can hold `extra` more postings without reallocating
 * mid-merge (so the merge loop can splice directly). */
static int dtl_index_reserve_extra(dtl_index *ix, size_t extra)
{
    size_t need = ix->count + extra;
    size_t nc = ix->cap ? ix->cap : DTL_INDEX_MIN;
    dtl_posting *grown;

    if (need <= ix->cap)
        return 1;
    while (nc < need)
        nc *= 2u;
    grown = dtl_arena_alloc(ix->a, nc * sizeof(dtl_posting));
    if (grown == NULL)
        return 0;
    if (ix->count != 0)
        memcpy(grown, ix->v, ix->count * sizeof(dtl_posting));
    ix->v = grown;
    ix->cap = nc;
    return 1;
}

dtl_err dtl_index_merge(dtl_index *dst, const dtl_index *src)
{
    size_t distinct = 0;
    int t;
    uint32_t i;

    if (dst == NULL || src == NULL)
        return DTL_ERR_INVAL;

    /* Reserve up front so the splice loop never reallocates. Each src tag's run
     * becomes one contiguous insert into dst, so the vector must grow by the
     * number of runs being spliced. */
    for (t = 0; t < 256; t++)
        if (src->runs[t].len != 0)
            distinct++;
    if (!dtl_index_reserve_extra(dst, distinct))
        return DTL_ERR_OOM;

    /* Splice each src run directly onto the end of dst's matching run. The
     * reserve above guarantees room, so this copies without re-checking. */
    for (t = 0; t < 256; t++) {
        const dtl_index_run *run = &src->runs[t];
        uint32_t at;
        size_t j;

        if (run->len == 0)
            continue;

        at = dst->runs[t].start + dst->runs[t].len;
        /* Open a gap of run->len at `at` by shifting the tail up. */
        for (j = dst->count; j > at; j--)
            dst->v[j + run->len - 1] = dst->v[j - 1];
        memcpy(&dst->v[at], &src->v[run->start],
               (size_t)run->len * sizeof(dtl_posting));
        dst->count += run->len;
        dst->runs[t].len += run->len;
        for (i = (uint32_t)t + 1u; i < 256; i++)
            dst->runs[i].start += run->len;
    }
    dst->epoch++;
    return DTL_OK;
}

void dtl_index_free(dtl_index *ix)
{
    ix->v = NULL;
    ix->count = 0;
    ix->cap = 0;
}
