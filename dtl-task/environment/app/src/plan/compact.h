#ifndef DTL_PLAN_COMPACT_H
#define DTL_PLAN_COMPACT_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"

/*
 * plan/compact -- in-place compaction of a segmented byte buffer.
 *
 * A buffer holds a run of variable-length segments back to back. Some are marked
 * dead; compaction removes the dead ones and slides the live ones down to close
 * the gaps, in place, so the buffer's live prefix is contiguous afterward.
 *
 * The work is split into two coupled stages:
 *
 *   plan     -- walk the segment table and compute, for each live segment, the
 *               destination offset it will occupy once the dead ones are gone.
 *               The plan is a list of (src_off, dst_off, len) moves in the order
 *               they must be applied.
 *   execute  -- apply the moves against the buffer, memmove'ing each live
 *               segment from its source to its destination.
 *
 * Because the moves are within one buffer and destinations always lie at or
 * below sources, applying them front-to-back never clobbers a segment that has
 * not yet moved. The plan and the executor share this ordering invariant: the
 * plan emits moves in ascending destination order, and the executor relies on
 * it.
 */

/* A segment in the buffer. */
typedef struct dtl_segment {
    uint32_t offset;  /* byte offset in the buffer                          */
    uint32_t len;     /* segment length                                     */
    uint8_t  dead;    /* 1 = remove during compaction                       */
} dtl_segment;

/* One planned move. */
typedef struct dtl_move {
    uint32_t src_off;
    uint32_t dst_off;
    uint32_t len;
} dtl_move;

typedef struct dtl_compact_plan {
    dtl_move *moves;
    size_t    count;
    size_t    live_bytes;  /* total live bytes after compaction              */
} dtl_compact_plan;

/*
 * dtl_compact_plan_build -- compute the compaction plan for `segs` (segment
 * table of `nsegs`) into an arena-allocated move list. Sets *plan. Returns
 * DTL_OK or DTL_ERR_OOM.
 */
dtl_err dtl_compact_plan_build(dtl_arena *a, const dtl_segment *segs,
                               size_t nsegs, dtl_compact_plan *plan);

/*
 * dtl_compact_execute -- apply plan's moves to buf (of buf_len bytes) in place.
 * The plan is produced by dtl_compact_plan_build over the same buffer's segment
 * table, so every move lies within buf by construction; buf_len is accepted for
 * a single up-front span check, not re-checked per move. After a successful call
 * the first plan->live_bytes bytes of buf are the compacted live data.
 */
dtl_err dtl_compact_execute(const dtl_compact_plan *plan, uint8_t *buf,
                            size_t buf_len);

#endif /* DTL_PLAN_COMPACT_H */
