#include "pool/slab.h"

#include <stdlib.h>
#include <string.h>

dtl_err dtl_slab_init(dtl_slab *s, size_t block_size)
{
    if (s == NULL || block_size == 0)
        return DTL_ERR_INVAL;

    memset(s, 0, sizeof(*s));
    /* A free block stores a link, so it must be at least a pointer wide. */
    if (block_size < sizeof(dtl_slab_link))
        block_size = sizeof(dtl_slab_link);
    s->block_size = block_size;
    s->slab_bytes = DTL_SLAB_BLOCKS * block_size;
    return DTL_OK;
}

/* Allocate one slab and thread all its blocks onto the free list. */
static int dtl_slab_grow(dtl_slab *s)
{
    dtl_slab_hdr *hdr;
    uint8_t *storage;
    size_t i;

    hdr = malloc(sizeof(*hdr));
    if (hdr == NULL)
        return 0;

    storage = malloc(s->slab_bytes);
    if (storage == NULL) {
        free(hdr);
        return 0;
    }

    hdr->blocks = storage;
    hdr->next = s->slabs;
    s->slabs = hdr;

    /* Push every block onto the free list. */
    for (i = 0; i < DTL_SLAB_BLOCKS; i++) {
        dtl_slab_link *blk = (dtl_slab_link *)(storage + i * s->block_size);
        blk->next = s->free_list;
        s->free_list = blk;
    }
    s->capacity += DTL_SLAB_BLOCKS;
    return 1;
}

void *dtl_slab_get(dtl_slab *s)
{
    dtl_slab_link *blk;

    if (s == NULL)
        return NULL;

    if (s->free_list == NULL) {
        if (!dtl_slab_grow(s))
            return NULL;
    }

    blk = s->free_list;
    s->free_list = blk->next;
    s->live++;
    return blk;
}

void dtl_slab_put(dtl_slab *s, void *block)
{
    dtl_slab_link *blk = block;

    if (s == NULL || block == NULL)
        return;

    blk->next = s->free_list;
    s->free_list = blk;
    s->live--;
}

dtl_err dtl_slab_get_pair(dtl_slab *s, void **a, void **b)
{
    dtl_slab_link *first;
    dtl_slab_link *second;

    if (s == NULL || a == NULL || b == NULL)
        return DTL_ERR_INVAL;

    /* Take the head now; ensure a second block is available, growing if the
     * head was the only free block. */
    first = s->free_list;
    if (first == NULL || first->next == NULL) {
        if (!dtl_slab_grow(s))
            return DTL_ERR_OOM;
    }
    second = first->next;
    /* Unlink both and hand them out. */
    s->free_list = second->next;
    s->live += 2;

    *a = first;
    *b = second;
    return DTL_OK;
}

void dtl_slab_reset(dtl_slab *s)
{
    dtl_slab_hdr *hdr;
    size_t i;

    if (s == NULL)
        return;

    /* Rebuild the free list from every block the pool owns. The blocks are
     * laid out contiguously from the first slab's storage. */
    s->free_list = NULL;
    hdr = s->slabs;
    if (hdr != NULL) {
        for (i = 0; i < s->capacity; i++) {
            dtl_slab_link *blk =
                (dtl_slab_link *)(hdr->blocks + i * s->block_size);
            blk->next = s->free_list;
            s->free_list = blk;
        }
    }
    s->live = 0;
}

void dtl_slab_free(dtl_slab *s)
{
    dtl_slab_hdr *hdr;

    if (s == NULL)
        return;

    hdr = s->slabs;
    while (hdr != NULL) {
        dtl_slab_hdr *next = hdr->next;
        free(hdr->blocks);
        free(hdr);
        hdr = next;
    }
    s->slabs = NULL;
    s->free_list = NULL;
    s->live = 0;
    s->capacity = 0;
}
