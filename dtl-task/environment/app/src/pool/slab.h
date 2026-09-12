#ifndef DTL_POOL_SLAB_H
#define DTL_POOL_SLAB_H

#include <stddef.h>
#include <stdint.h>

#include "core/err.h"

/*
 * pool/slab -- a fixed-block recycler backed by raw allocations.
 *
 * Unlike the arena, which owns one lifetime for everything, a slab pool hands
 * out same-sized blocks that are individually returned and reused. The report
 * tools use it for the transient scratch a phase needs per record: check a
 * block out, fill it, hand it downstream, release it when the phase moves on.
 *
 * Storage is a list of slabs. Each slab is one malloc of many blocks; free
 * blocks are threaded on an intrusive free list, so checkout and release are
 * O(1) and touch no allocator. When the free list empties a new slab is
 * allocated and its blocks are pushed. dtl_slab_reset returns every block to
 * the free list without freeing slabs, so a pool is cheaply reused across
 * records; dtl_slab_free releases the slabs themselves.
 *
 * A checked-out block is valid until it is released or the pool is reset/freed.
 * Releasing a block returns it to the free list for reuse; using it afterward is
 * a caller error the pool does not police.
 */

/* Blocks per slab. A slab is one allocation of DTL_SLAB_BLOCKS * block_size. */
#define DTL_SLAB_BLOCKS 64u

typedef struct dtl_slab_hdr {
    struct dtl_slab_hdr *next;   /* next slab in the list                    */
    uint8_t             *blocks; /* the block storage for this slab          */
} dtl_slab_hdr;

typedef struct dtl_slab_link {
    struct dtl_slab_link *next;  /* intrusive free-list link, in-block       */
} dtl_slab_link;

typedef struct dtl_slab {
    size_t          block_size;  /* bytes per block (>= sizeof(void*))       */
    size_t          slab_bytes;  /* cached DTL_SLAB_BLOCKS * block_size      */
    dtl_slab_hdr   *slabs;       /* list of allocated slabs                  */
    dtl_slab_link  *free_list;   /* threaded free blocks                     */
    size_t          live;        /* blocks currently checked out             */
    size_t          capacity;    /* total blocks across all slabs            */
} dtl_slab;

/*
 * dtl_slab_init -- prepare a pool of block_size-byte blocks. block_size is
 * rounded up to at least a pointer so a free block can hold its link. No slab is
 * allocated until the first checkout.
 */
dtl_err dtl_slab_init(dtl_slab *s, size_t block_size);

/*
 * dtl_slab_get -- check out one block, or NULL on allocation failure. The bytes
 * are uninitialised. Valid until released or the pool is reset/freed.
 */
void *dtl_slab_get(dtl_slab *s);

/*
 * dtl_slab_put -- return a block to the free list for reuse. The block must have
 * come from this pool and not already be free.
 */
void dtl_slab_put(dtl_slab *s, void *block);

/*
 * dtl_slab_get_pair -- check out two blocks at once for a phase that needs a
 * source and destination scratch. Sets *a and *b and returns DTL_OK, or
 * DTL_ERR_OOM if the pool cannot supply two.
 */
dtl_err dtl_slab_get_pair(dtl_slab *s, void **a, void **b);

/*
 * dtl_slab_reset -- return every block to the free list without releasing slabs.
 * Every previously checked-out block is invalidated.
 */
void dtl_slab_reset(dtl_slab *s);

/* dtl_slab_free -- release every slab; the pool returns to its initial state. */
void dtl_slab_free(dtl_slab *s);

#endif /* DTL_POOL_SLAB_H */
