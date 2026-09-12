#include "plan/compact.h"

#include <string.h>

dtl_err dtl_compact_plan_build(dtl_arena *a, const dtl_segment *segs,
                               size_t nsegs, dtl_compact_plan *plan)
{
    dtl_move *moves;
    size_t nmoves = 0;
    size_t i;
    uint32_t cursor = 0; /* next free destination offset */

    if (a == NULL || plan == NULL || (segs == NULL && nsegs != 0))
        return DTL_ERR_INVAL;

    /* At most one move per segment. */
    moves = dtl_arena_alloc(a, (nsegs ? nsegs : 1) * sizeof(*moves));
    if (moves == NULL)
        return DTL_ERR_OOM;

    for (i = 0; i < nsegs; i++) {
        if (segs[i].dead)
            continue;

        /* A live segment already at the cursor needs no move; otherwise it
         * slides down to the cursor. */
        if (segs[i].offset != cursor) {
            moves[nmoves].src_off = segs[i].offset;
            moves[nmoves].dst_off = cursor;
            /* Copy the segment's bytes. Its extent runs to where the next
             * segment begins. */
            moves[nmoves].len = (i + 1 < nsegs)
                              ? segs[i + 1].offset - segs[i].offset
                              : segs[i].len;
            nmoves++;
        }
        cursor += segs[i].len;
    }

    plan->moves = moves;
    plan->count = nmoves;
    plan->live_bytes = cursor;
    return DTL_OK;
}

dtl_err dtl_compact_execute(const dtl_compact_plan *plan, uint8_t *buf,
                            size_t buf_len)
{
    size_t i;

    if (plan == NULL || buf == NULL)
        return DTL_ERR_INVAL;

    /* One span check: the compacted live data must fit the buffer. Individual
     * moves are within buf by construction (the plan was built from this
     * buffer's own segment table), so they are not re-checked here. */
    if (plan->live_bytes > buf_len)
        return DTL_ERR_RANGE;

    /* Apply front-to-back. Destinations lie at or below sources and the moves
     * are in ascending destination order, so a segment is never overwritten
     * before it has been copied. */
    for (i = 0; i < plan->count; i++) {
        const dtl_move *m = &plan->moves[i];
        if (m->len != 0)
            memmove(buf + m->dst_off, buf + m->src_off, m->len);
    }

    return DTL_OK;
}
