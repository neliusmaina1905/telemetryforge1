#ifndef DTL_STREAM_REASSEMBLE_H
#define DTL_STREAM_REASSEMBLE_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"

/*
 * stream/reassemble -- ordered delivery over an unordered link.
 *
 * A lossy transport hands the receiver numbered fragments in whatever order
 * they arrive. Each fragment carries the byte offset it occupies in the
 * original stream and its length; the reassembler restores contiguous order
 * and hands the caller each maximal run of bytes that has become contiguous
 * from the low-water mark, exactly once, in order.
 *
 * The reassembler holds a bounded window: fragments whose offset lies within
 * [base, base + window) are buffered, gaps and all, until the bytes just above
 * base fill in, at which point the newly-contiguous prefix is delivered and
 * base advances past it. A fragment entirely below base is a duplicate and is
 * dropped. A fragment reaching at or beyond base + window does not fit the
 * window and is rejected with DTL_ERR_RANGE, so a peer cannot force unbounded
 * buffering by advertising a far-future offset.
 *
 * Delivery is via callback. The bytes handed to the callback live in the
 * reassembler's contiguous buffer and stay valid until the call returns; a
 * consumer that needs them afterward copies them out.
 */

/* Default span of the reassembly window in bytes. */
#define DTL_REASM_WINDOW 65536u

typedef struct dtl_reasm_event {
    uint64_t       offset;   /* stream offset of the first delivered byte    */
    const uint8_t *data;     /* len contiguous bytes                         */
    size_t         len;
} dtl_reasm_event;

/* Return DTL_OK to continue; any other code aborts the insert with that code. */
typedef dtl_err (*dtl_reasm_fn)(const dtl_reasm_event *ev, void *user);

typedef struct dtl_reasm {
    dtl_reasm_fn     on_data;
    void            *user;

    uint64_t         base;       /* low-water mark: everything below delivered*/
    size_t           window;     /* window span in bytes                     */

    /* Staging buffer for out-of-order fragment bytes, indexed by (offset-base).
     * Sized to the window; a fragment's bytes live at staging[offset - base]. */
    uint8_t         *staging;
    size_t           staging_cap;

    /* Presence bitmap: one bit per staged byte, so the contiguous prefix above
     * base can be measured without scanning the fragment list. */
    uint8_t         *filled;
    size_t           filled_cap;  /* bytes in the bitmap                     */

    uint64_t         delivered;   /* total bytes handed to the callback      */
    uint64_t         duplicates;  /* fragments dropped as wholly below base  */
} dtl_reasm;

/*
 * dtl_reasm_init -- prepare a reassembler over an arena. window is the buffer
 * span; pass 0 for DTL_REASM_WINDOW. The staging buffer and bitmap are
 * allocated up front from a and live for the arena's lifetime.
 */
dtl_err dtl_reasm_init(dtl_reasm *r, dtl_arena *a, size_t window,
                       dtl_reasm_fn on_data, void *user);

/*
 * dtl_reasm_insert -- offer one fragment: len bytes belonging at stream offset
 * `offset`. Buffers it, then delivers whatever contiguous prefix above base has
 * become complete. Returns DTL_OK, DTL_ERR_RANGE if the fragment reaches beyond
 * the window, the callback's code if it aborted, or DTL_ERR_OOM.
 */
dtl_err dtl_reasm_insert(dtl_reasm *r, uint64_t offset,
                         const uint8_t *data, size_t len);

/*
 * dtl_reasm_missing -- number of bytes still missing below the highest buffered
 * offset, i.e. the total size of the gaps holding delivery back. Zero when the
 * buffered region is already contiguous from base.
 */
size_t dtl_reasm_missing(const dtl_reasm *r);

#endif /* DTL_STREAM_REASSEMBLE_H */
