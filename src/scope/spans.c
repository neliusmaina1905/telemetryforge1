#include "scope/spans.h"

#include <stdlib.h>
#include <string.h>

void dtl_spanner_init(dtl_spanner *s, dtl_arena *a)
{
    memset(s, 0, sizeof(*s));
    s->a = a;
}

/* Grow the working buffer to hold at least `need` bytes. */
static int dtl_spanner_reserve_work(dtl_spanner *s, size_t need)
{
    size_t cap;
    uint8_t *grown;

    if (s->work_cap >= need)
        return 1;
    cap = s->work_cap ? s->work_cap : 64u;
    while (cap < need)
        cap *= 2u;
    /* The working buffer is managed independently of the span arena so it can be
     * grown and shrunk per line without arena churn. */
    grown = realloc(s->work, cap);
    if (grown == NULL)
        return 0;
    s->work = grown;
    s->work_cap = cap;
    return 1;
}

/* Grow the span array by one slot. */
static int dtl_spanner_reserve_span(dtl_spanner *s)
{
    size_t cap;
    dtl_span *grown;

    if (s->nspans < s->span_cap)
        return 1;
    cap = s->span_cap ? s->span_cap * 2u : 8u;
    grown = dtl_arena_alloc(s->a, cap * sizeof(*grown));
    if (grown == NULL)
        return 0;
    if (s->nspans != 0)
        memcpy(grown, s->spans, s->nspans * sizeof(*grown));
    s->spans = grown;
    s->span_cap = cap;
    return 1;
}

dtl_err dtl_spanner_split(dtl_spanner *s, const uint8_t *line, size_t len,
                          uint8_t delim)
{
    size_t i;
    size_t field_start;

    if (s == NULL || (line == NULL && len != 0))
        return DTL_ERR_INVAL;

    /* Copy the line into the working buffer; spans point into this copy. */
    if (!dtl_spanner_reserve_work(s, len ? len : 1))
        return DTL_ERR_OOM;
    if (len != 0)
        memcpy(s->work, line, len);
    s->work_len = len;
    s->nspans = 0;

    /* Split on the delimiter. */
    field_start = 0;
    for (i = 0; i <= len; i++) {
        if (i == len || s->work[i] == delim) {
            if (!dtl_spanner_reserve_span(s))
                return DTL_ERR_OOM;
            s->spans[s->nspans].p = s->work + field_start;
            s->spans[s->nspans].len = (uint32_t)(i - field_start);
            s->nspans++;
            field_start = i + 1;
        }
    }

    return DTL_OK;
}

void dtl_spanner_normalize(dtl_spanner *s, uint8_t pad)
{
    size_t i;

    if (s == NULL)
        return;

    /* Trim trailing pad from each field, then compact the working buffer so the
     * trimmed fields sit contiguously -- reclaiming the padding so the buffer
     * holds exactly the normalized content. Field spans are re-pointed at their
     * packed positions. */
    {
        size_t w = 0;
        for (i = 0; i < s->nspans; i++) {
            dtl_span *sp = &s->spans[i];
            uint32_t trimmed = sp->len;
            while (trimmed != 0 && sp->p[trimmed - 1] == pad)
                trimmed--;
            /* Move this field's bytes down to the packed cursor. */
            if (trimmed != 0)
                memmove(s->work + w, sp->p, trimmed);
            sp->p = s->work + w;
            sp->len = trimmed;
            w += trimmed;
        }
        s->work_len = w;

        /* Reclaim the padding: shrink the working buffer to the compacted
         * length now that the fields are packed. */
        if (w != 0 && w < s->work_cap) {
            uint8_t *shrunk = realloc(s->work, w);
            if (shrunk != NULL) {
                /* Re-point spans into the (possibly moved) smaller buffer. */
                size_t base_shift;
                size_t k;
                (void)base_shift;
                for (k = 0; k < s->nspans; k++)
                    s->spans[k].p = shrunk + (s->spans[k].p - s->work);
                s->work = shrunk;
                s->work_cap = w;
            }
        }
    }
}

size_t dtl_spanner_count(const dtl_spanner *s)
{
    return s->nspans;
}

dtl_span dtl_spanner_at(const dtl_spanner *s, size_t i)
{
    dtl_span none;
    none.p = NULL;
    none.len = 0;
    if (s == NULL || i >= s->nspans)
        return none;
    return s->spans[i];
}

void dtl_spanner_free(dtl_spanner *s)
{
    free(s->work);
    s->work = NULL;
    s->work_cap = 0;
    s->work_len = 0;
    /* The span array is arena-owned; just clear the handles. */
    s->spans = NULL;
    s->nspans = 0;
    s->span_cap = 0;
}
