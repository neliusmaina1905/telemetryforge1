#ifndef DTL_STREAM_FEED_H
#define DTL_STREAM_FEED_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"
#include "format/tlv.h"
#include "records/record.h"

/*
 * stream/feed -- incremental TLV decoder for transport-sized chunks.
 *
 * report/walk decodes a container that is already whole in memory. A device
 * link delivers the same byte sequence in arbitrary pieces, so the framing
 * cursor has to survive across calls. dtl_feed is that cursor: the caller
 * pushes chunks in wire order and the feed invokes on_record once per complete
 * TLV item, in order, regardless of where the chunk boundaries fall.
 *
 * A record is emitted by one of three routes, chosen by how the item sits
 * relative to the chunk:
 *
 *   whole   the 3-byte header and the entire payload are present in the chunk.
 *           val borrows the chunk directly; nothing is copied.
 *   spanned the header is present but the payload runs past the chunk end. The
 *           payload accumulates in the feed's carry buffer across as many
 *           pushes as it takes, and val borrows the carry buffer.
 *   split   the header itself straddles the boundary. Its bytes stage in the
 *           feed until all three have arrived, after which the item continues
 *           as whole or spanned.
 *
 * Lifetime: the val pointer handed to on_record is borrowed and stays valid
 * for the duration of that callback. A consumer that needs the bytes later
 * copies them out.
 *
 * The feed never buffers more than DTL_FEED_MAX_RECORD bytes of payload, so a
 * hostile length field costs bounded memory.
 */

/* Largest payload the feed will assemble; matches the u16 TLV length field. */
#define DTL_FEED_MAX_RECORD 65535u

/* Bytes in a TLV header: tag u8 + len u16. */
#define DTL_FEED_HDR_LEN 3u

typedef struct dtl_feed_event {
    dtl_tlv          tlv;      /* framing of the completed item              */
    size_t           index;    /* 0-based ordinal across the whole stream    */
    size_t           chunk;    /* 0-based index of the push that completed it*/
    /*
     * Where tlv.val points. 1 = into the chunk the caller just supplied;
     * 0 = into the feed's carry buffer, which the next spanned item reuses.
     */
    unsigned         from_chunk;
} dtl_feed_event;

/* Return DTL_OK to continue; any other code aborts the push with that code. */
typedef dtl_err (*dtl_feed_fn)(const dtl_feed_event *ev, void *user);

typedef enum dtl_feed_state {
    DTL_FEED_WANT_HEADER = 0,  /* staging or about to read a TLV header      */
    DTL_FEED_WANT_PAYLOAD      /* header known, accumulating payload bytes   */
} dtl_feed_state;

typedef struct dtl_feed {
    dtl_feed_fn     on_record;
    void           *user;

    dtl_feed_state  state;

    /* Staged header bytes, for an item whose header straddles a boundary. */
    uint8_t         hdr[DTL_FEED_HDR_LEN];
    unsigned        hdr_len;

    /* Payload accumulator for spanned items. carry_len is how much of it is
     * filled; carry_cap is how much is allocated. */
    uint8_t        *carry;
    size_t          carry_len;
    size_t          carry_cap;

    /* Framing of the item currently being assembled. */
    uint8_t         cur_tag;
    uint16_t        cur_len;

    size_t          index;     /* items emitted so far                       */
    size_t          chunk;     /* pushes accepted so far                     */
} dtl_feed;

/*
 * dtl_feed_init -- prepare an empty feed. No memory is allocated until an item
 * actually spans a chunk boundary.
 */
void dtl_feed_init(dtl_feed *f, dtl_feed_fn on_record, void *user);

/*
 * dtl_feed_push -- consume one chunk. Emits every item that completes within
 * it and retains any trailing partial item for the next push. Returns DTL_OK,
 * the code returned by on_record if it aborted, DTL_ERR_RANGE for a payload
 * over DTL_FEED_MAX_RECORD, or DTL_ERR_OOM.
 *
 * On success *out_consumed holds the number of bytes of this chunk that were
 * absorbed, which the caller uses to advance its own cursor.
 */
dtl_err dtl_feed_push(dtl_feed *f, const uint8_t *data, size_t len,
                      size_t *out_consumed);

/*
 * dtl_feed_finish -- assert that the stream ended on an item boundary.
 * Returns DTL_OK when nothing is half-assembled, else DTL_ERR_TRUNCATED.
 */
dtl_err dtl_feed_finish(const dtl_feed *f);

/*
 * dtl_feed_reset -- drop any partial item and return the feed to its initial
 * framing state so the next push starts a fresh stream. Counters are cleared.
 */
void dtl_feed_reset(dtl_feed *f);

/* dtl_feed_free -- release the carry buffer. The feed may be re-init'd after. */
void dtl_feed_free(dtl_feed *f);

#endif /* DTL_STREAM_FEED_H */
