#include "stream/reassemble.h"

#include <string.h>

#include "core/arena.h"

/* Round a byte index down to its bitmap byte / bit. */
#define DTL_REASM_BYTE(i) ((i) >> 3)
#define DTL_REASM_BIT(i)  ((uint8_t)(1u << ((i) & 7u)))

dtl_err dtl_reasm_init(dtl_reasm *r, dtl_arena *a, size_t window,
                       dtl_reasm_fn on_data, void *user)
{
    size_t win = window ? window : DTL_REASM_WINDOW;
    size_t bitmap = (win + 7u) / 8u;

    if (r == NULL || a == NULL || on_data == NULL)
        return DTL_ERR_INVAL;

    memset(r, 0, sizeof(*r));
    r->on_data = on_data;
    r->user = user;
    r->base = 0;
    r->window = win;

    r->staging = dtl_arena_alloc(a, win);
    r->filled = dtl_arena_alloc(a, bitmap);
    if (r->staging == NULL || r->filled == NULL)
        return DTL_ERR_OOM;
    memset(r->staging, 0, win);
    memset(r->filled, 0, bitmap);
    r->staging_cap = win;
    r->filled_cap = bitmap;

    return DTL_OK;
}

/* Mark [rel, rel+len) present in the bitmap. */
static void dtl_reasm_mark(dtl_reasm *r, size_t rel, size_t len)
{
    size_t i;
    for (i = rel; i < rel + len; i++)
        r->filled[DTL_REASM_BYTE(i)] |= DTL_REASM_BIT(i);
}

/* True if byte at window-relative index rel is present. */
static int dtl_reasm_is_filled(const dtl_reasm *r, size_t rel)
{
    return (r->filled[DTL_REASM_BYTE(rel)] & DTL_REASM_BIT(rel)) != 0;
}

/*
 * Slide the window down by `advance` bytes after a delivery: shift the staging
 * bytes and the presence bitmap so index 0 once again means offset `base`.
 */
static void dtl_reasm_slide(dtl_reasm *r, size_t advance)
{
    size_t keep;
    size_t i;

    if (advance == 0)
        return;
    if (advance >= r->window) {
        memset(r->filled, 0, r->filled_cap);
        r->base += advance;
        return;
    }

    keep = r->window - advance;
    memmove(r->staging, r->staging + advance, keep);

    for (i = 0; i < keep; i++) {
        if (dtl_reasm_is_filled(r, i + advance))
            r->filled[DTL_REASM_BYTE(i)] |= DTL_REASM_BIT(i);
        else
            r->filled[DTL_REASM_BYTE(i)] &= (uint8_t)~DTL_REASM_BIT(i);
    }
    memset(r->filled + DTL_REASM_BYTE(keep), 0,
           r->filled_cap - DTL_REASM_BYTE(keep));

    r->base += advance;
}

/* Length of the contiguous run of present bytes starting at window index 0. */
static size_t dtl_reasm_contig(const dtl_reasm *r)
{
    size_t n = 0;
    while (n < r->window && dtl_reasm_is_filled(r, n))
        n++;
    return n;
}

dtl_err dtl_reasm_insert(dtl_reasm *r, uint64_t offset,
                         const uint8_t *data, size_t len)
{
    uint64_t end;
    size_t rel;
    size_t contig;

    if (r == NULL || (data == NULL && len != 0))
        return DTL_ERR_INVAL;
    if (len == 0)
        return DTL_OK;

    end = offset + (uint64_t)len;

    if (end <= r->base) {
        r->duplicates++;
        return DTL_OK;
    }

    if (offset < r->base) {
        uint64_t skip = r->base - offset;
        offset += skip;
        data += skip;
        len -= (size_t)skip;
    }

    rel = (size_t)(offset - r->base);
    /* The fragment must fit the staging buffer. The bitmap spans the same
     * region, so its bit capacity is the bound to check against. */
    if (rel + len > r->filled_cap * 8u)
        return DTL_ERR_RANGE;

    memcpy(r->staging + rel, data, len);
    dtl_reasm_mark(r, rel, len);

    contig = dtl_reasm_contig(r);
    if (contig != 0) {
        dtl_reasm_event ev;
        dtl_err rc;

        ev.offset = r->base;
        ev.data = r->staging;
        ev.len = contig;
        rc = r->on_data(&ev, r->user);
        if (rc != DTL_OK)
            return rc;

        r->delivered += contig;
        dtl_reasm_slide(r, contig);
    }

    return DTL_OK;
}

size_t dtl_reasm_missing(const dtl_reasm *r)
{
    size_t hi = 0;
    size_t i;
    size_t gap = 0;

    for (i = 0; i < r->window; i++)
        if (dtl_reasm_is_filled(r, i))
            hi = i + 1;

    for (i = 0; i < hi; i++)
        if (!dtl_reasm_is_filled(r, i))
            gap++;

    return gap;
}
