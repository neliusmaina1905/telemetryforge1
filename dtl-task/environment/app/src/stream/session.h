#ifndef DTL_STREAM_SESSION_H
#define DTL_STREAM_SESSION_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"
#include "records/record.h"
#include "stream/feed.h"

/*
 * stream/session -- batching consumer for a link-delivered record stream.
 *
 * A session sits on top of stream/feed and turns framed items into parsed
 * records. Rather than parsing each item as it completes, the session gathers
 * the items of a link burst and parses them together at the burst boundary:
 * the typed parsers touch one arena in one pass, which is measurably cheaper
 * than interleaving them with the framing work on a slow link.
 *
 * A burst is delimited by dtl_session_mark. Records parsed from a burst are
 * appended to the session's record vector and stay valid for the lifetime of
 * the session arena, so a caller may walk them after any number of bursts.
 */

/* Items gathered before a burst is parsed regardless of an explicit mark. */
#define DTL_SESSION_BURST 64u

typedef struct dtl_session_item {
    uint8_t        tag;
    uint16_t       len;
    const uint8_t *val;   /* framing payload for this item */
} dtl_session_item;

typedef struct dtl_session {
    dtl_arena        *a;
    dtl_feed          feed;

    /* Items framed but not yet parsed. */
    dtl_session_item *pending;
    size_t            pending_count;
    size_t            pending_cap;

    /* Records parsed out of completed bursts. */
    dtl_record       *recs;
    size_t            rec_count;
    size_t            rec_cap;

    size_t            framing_errors;
    size_t            parse_errors;
} dtl_session;

/*
 * dtl_session_init -- bind a session to an arena. The arena backs the pending
 * vector, the record vector, and every payload the typed parsers allocate.
 */
dtl_err dtl_session_init(dtl_session *s, dtl_arena *a);

/*
 * dtl_session_push -- feed one link chunk. Frames the items it contains and
 * parses a burst whenever DTL_SESSION_BURST items have accumulated.
 */
dtl_err dtl_session_push(dtl_session *s, const uint8_t *data, size_t len);

/*
 * dtl_session_mark -- close the current burst early, parsing whatever has been
 * framed so far. Call at the end of a transfer.
 */
dtl_err dtl_session_mark(dtl_session *s);

/* dtl_session_free -- release the feed's carry buffer. The arena is the
 * caller's to free. */
void dtl_session_free(dtl_session *s);

#endif /* DTL_STREAM_SESSION_H */
