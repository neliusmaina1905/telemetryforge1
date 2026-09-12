#ifndef DTL_NET_REPLAY_H
#define DTL_NET_REPLAY_H

#include <stddef.h>
#include <stdint.h>

#include "core/err.h"

/*
 * net/replay -- a retransmit window holding sent frames until acknowledged.
 *
 * A reliable sender keeps each transmitted frame buffered until the peer acks
 * its sequence number, so an unacked frame can be resent. The window stores a
 * bounded number of in-flight frames keyed by sequence; acking a sequence (and
 * everything before it) releases those frames, and a resend hands back the
 * still-buffered bytes for a given sequence.
 *
 * Each stored frame owns a heap copy of its payload, taken at store time so the
 * caller may reuse its send buffer immediately. Releasing a frame frees that
 * copy. A frame handed back by dtl_replay_get is borrowed: it is valid until the
 * frame is released by an ack, so a caller resending must finish with the bytes
 * before acking past them.
 */

/* Maximum frames in flight; storing past this is DTL_ERR_RANGE. */
#define DTL_REPLAY_WINDOW 256u

typedef struct dtl_replay_slot {
    uint32_t seq;        /* sequence number of this frame                    */
    uint8_t *payload;    /* owned heap copy                                  */
    uint32_t len;        /* payload length                                   */
    uint8_t  in_use;     /* 1 while this slot holds a live frame             */
} dtl_replay_slot;

typedef struct dtl_replay {
    dtl_replay_slot slots[DTL_REPLAY_WINDOW];
    uint32_t        base;    /* lowest unacked sequence                      */
    uint32_t        next;    /* next sequence to be stored                   */
    size_t          live;    /* frames currently buffered                    */
} dtl_replay;

/* dtl_replay_init -- empty window; base and next start at seq. */
void dtl_replay_init(dtl_replay *r, uint32_t start_seq);

/*
 * dtl_replay_store -- buffer a copy of a frame under the next sequence, writing
 * it through *out_seq. Returns DTL_ERR_RANGE if the window is full, DTL_ERR_OOM
 * if the copy cannot be allocated.
 */
dtl_err dtl_replay_store(dtl_replay *r, const uint8_t *payload, uint32_t len,
                         uint32_t *out_seq);

/*
 * dtl_replay_get -- borrow the buffered payload for seq for a resend. Sets *out
 * and *out_len and returns DTL_OK, or DTL_ERR_RANGE if seq is not buffered.
 * The bytes are valid until seq is released by an ack.
 */
dtl_err dtl_replay_get(const dtl_replay *r, uint32_t seq,
                       const uint8_t **out, uint32_t *out_len);

/*
 * dtl_replay_ack -- release every buffered frame with sequence <= seq, freeing
 * their payload copies and advancing base. Returns the number released.
 */
size_t dtl_replay_ack(dtl_replay *r, uint32_t seq);

/*
 * dtl_replay_drop -- release a single buffered frame by sequence without
 * advancing base (used when a frame is superseded before its ack). Returns
 * DTL_OK if it was buffered, DTL_ERR_RANGE otherwise.
 */
dtl_err dtl_replay_drop(dtl_replay *r, uint32_t seq);

/* dtl_replay_free -- release every buffered frame and reset the window. */
void dtl_replay_free(dtl_replay *r);

#endif /* DTL_NET_REPLAY_H */
