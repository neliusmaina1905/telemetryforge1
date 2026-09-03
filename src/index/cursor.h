#ifndef DTL_INDEX_CURSOR_H
#define DTL_INDEX_CURSOR_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"

/*
 * index/cursor -- a growable posting list with forward cursors.
 *
 * A posting index maps a record tag to the ordered list of positions where
 * records of that tag occur. The list grows as a walk feeds it postings; a
 * cursor iterates one tag's postings in order and is the shape the report tools
 * consume the index through.
 *
 * The list stores postings in tag-major order inside a single growable vector,
 * with a small per-tag directory pointing at each tag's run. Appending a
 * posting may grow the vector (moving it) and may extend a tag's run (shifting
 * later tags' runs along), so the directory is the stable handle; raw indices
 * into the vector are not.
 *
 * A cursor caches its tag's run bounds when it is opened. Appends are allowed
 * while cursors are open -- a walk commonly appends and reads in the same pass
 * -- so a cursor exposes dtl_cursor_valid to check whether an intervening
 * append has moved the run it was reading.
 */

typedef struct dtl_posting {
    uint32_t record_index;   /* global ordinal of the record                 */
    uint16_t section_index;  /* section it came from                         */
    uint16_t flags;          /* caller-defined                               */
} dtl_posting;

/* Per-tag directory entry: where this tag's run sits in the vector. */
typedef struct dtl_index_run {
    uint32_t start;          /* first posting index in the vector            */
    uint32_t len;            /* number of postings for this tag              */
} dtl_index_run;

typedef struct dtl_index {
    dtl_arena     *a;
    dtl_posting   *v;        /* single vector, tag-major                     */
    size_t         count;    /* postings in use                             */
    size_t         cap;      /* vector capacity                             */
    dtl_index_run  runs[256];/* directory, indexed by tag                    */
    uint64_t       epoch;    /* bumped on every mutation that moves postings */
} dtl_index;

typedef struct dtl_cursor {
    const dtl_index *idx;
    uint8_t          tag;
    uint32_t         pos;    /* next posting within the tag's run            */
    uint32_t         run_start;
    uint32_t         run_len;
    uint64_t         epoch;  /* index epoch when the cursor was opened       */
} dtl_cursor;

/* dtl_index_init -- empty index over an arena. */
dtl_err dtl_index_init(dtl_index *ix, dtl_arena *a);

/*
 * dtl_index_append -- record a posting for tag. Postings for a tag stay
 * contiguous, so this inserts at the end of tag's run, shifting the runs of all
 * higher tags up by one. Grows the vector when full. Bumps the epoch.
 */
dtl_err dtl_index_append(dtl_index *ix, uint8_t tag, dtl_posting p);

/*
 * dtl_cursor_open -- position a cursor at the first posting of tag. Captures the
 * tag's current run bounds and the index epoch.
 */
dtl_err dtl_cursor_open(dtl_cursor *c, const dtl_index *ix, uint8_t tag);

/*
 * dtl_cursor_valid -- 1 while the cursor's cached run still matches the index,
 * 0 once an append has bumped the epoch. A consumer re-opens on invalidation.
 */
int dtl_cursor_valid(const dtl_cursor *c);

/*
 * dtl_cursor_next -- return the next posting through *out and advance, or
 * DTL_ERR_RANGE at the end of the run. Reads the live vector through the cached
 * run bounds.
 */
dtl_err dtl_cursor_next(dtl_cursor *c, dtl_posting *out);

/*
 * dtl_cursor_seek -- position the cursor at the k-th posting of its run and
 * return it through *out, or DTL_ERR_RANGE if k is past the run. Random access
 * for consumers that skip rather than scan.
 */
dtl_err dtl_cursor_seek(dtl_cursor *c, uint32_t k, dtl_posting *out);

/*
 * dtl_index_merge -- append every posting from src into dst, preserving per-tag
 * order. dst grows once up front to hold both. Returns DTL_OK or DTL_ERR_OOM.
 */
dtl_err dtl_index_merge(dtl_index *dst, const dtl_index *src);

/* dtl_index_free -- release the vector; the arena is the caller's. */
void dtl_index_free(dtl_index *ix);

#endif /* DTL_INDEX_CURSOR_H */
