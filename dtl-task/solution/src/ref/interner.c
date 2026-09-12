#include "ref/interner.h"

#include <stdlib.h>
#include <string.h>

/* FNV-1a over the bytes, for content lookup. */
static uint32_t dtl_intern_hash(const uint8_t *data, uint32_t len)
{
    uint32_t h = 2166136261u;
    uint32_t i;
    for (i = 0; i < len; i++) {
        h ^= data[i];
        h *= 16777619u;
    }
    return h;
}

void dtl_interner_init(dtl_interner *in)
{
    memset(in, 0, sizeof(*in));
}

/* Grow the entry table by one slot; index 0 is reserved so handles are 1-based. */
static int dtl_interner_reserve(dtl_interner *in)
{
    size_t cap;
    dtl_intern_entry *grown;

    if (in->count == 0) {
        /* First allocation: reserve slot 0 as the "none" sentinel. */
        cap = 8u;
        grown = calloc(cap, sizeof(*grown));
        if (grown == NULL)
            return 0;
        in->entries = grown;
        in->cap = cap;
        in->count = 1; /* slot 0 reserved */
        return 1;
    }
    if (in->count < in->cap)
        return 1;

    cap = in->cap * 2u;
    grown = realloc(in->entries, cap * sizeof(*grown));
    if (grown == NULL)
        return 0;
    memset(grown + in->cap, 0, (cap - in->cap) * sizeof(*grown));
    in->entries = grown;
    in->cap = cap;
    return 1;
}

/* Find a live entry with matching content; return its handle or NONE. */
static dtl_handle dtl_intern_find(const dtl_interner *in, const uint8_t *data,
                                  uint32_t len, uint32_t hash)
{
    size_t i;
    for (i = 1; i < in->count; i++) {
        const dtl_intern_entry *e = &in->entries[i];
        if (e->data != NULL && e->hash == hash && e->len == len &&
            memcmp(e->data, data, len) == 0)
            return (dtl_handle)i;
    }
    return DTL_HANDLE_NONE;
}

dtl_err dtl_intern(dtl_interner *in, const uint8_t *data, uint32_t len,
                   dtl_handle *out)
{
    uint32_t hash;
    dtl_handle existing;
    size_t slot;
    dtl_intern_entry *e;
    uint8_t *copy;

    if (in == NULL || out == NULL || (data == NULL && len != 0))
        return DTL_ERR_INVAL;

    if (!dtl_interner_reserve(in))
        return DTL_ERR_OOM;

    hash = dtl_intern_hash(data, len);

    /* Share an existing identical entry: bump its count and return its handle.
     * The empty string is a shared constant, so its handle is handed out
     * without a per-caller reference. */
    existing = dtl_intern_find(in, data, len, hash);
    if (existing != DTL_HANDLE_NONE) {
        if (len != 0)
            in->entries[existing].refs++;
        *out = existing;
        return DTL_OK;
    }

    /* Reuse a freed hole if one exists, else append. */
    slot = 0;
    {
        size_t i;
        for (i = 1; i < in->count; i++) {
            if (in->entries[i].data == NULL) {
                slot = i;
                break;
            }
        }
    }
    if (slot == 0) {
        if (!dtl_interner_reserve(in))
            return DTL_ERR_OOM;
        slot = in->count++;
    }

    copy = malloc(len ? len : 1);
    if (copy == NULL)
        return DTL_ERR_OOM;
    if (len != 0)
        memcpy(copy, data, len);

    e = &in->entries[slot];
    e->data = copy;
    e->len = len;
    e->refs = 1;
    e->hash = hash;
    in->live++;

    *out = (dtl_handle)slot;
    return DTL_OK;
}

dtl_err dtl_intern_get(const dtl_interner *in, dtl_handle h,
                       const uint8_t **p, uint32_t *n)
{
    const dtl_intern_entry *e;

    if (in == NULL || p == NULL || n == NULL)
        return DTL_ERR_INVAL;
    if (h == DTL_HANDLE_NONE || (size_t)h >= in->count)
        return DTL_ERR_RANGE;

    e = &in->entries[h];
    if (e->data == NULL)
        return DTL_ERR_RANGE; /* freed slot */

    *p = e->data;
    *n = e->len;
    return DTL_OK;
}

void dtl_intern_release(dtl_interner *in, dtl_handle h)
{
    dtl_intern_entry *e;

    if (in == NULL || h == DTL_HANDLE_NONE || (size_t)h >= in->count)
        return;

    e = &in->entries[h];
    if (e->data == NULL || e->refs == 0)
        return; /* already free */

    e->refs--;
    if (e->refs == 0) {
        free(e->data);
        e->data = NULL;
        e->len = 0;
        e->hash = 0;
        in->live--;
    }
}

void dtl_interner_free(dtl_interner *in)
{
    size_t i;

    if (in == NULL)
        return;
    for (i = 1; i < in->count; i++)
        free(in->entries[i].data);
    free(in->entries);
    memset(in, 0, sizeof(*in));
}
