#ifndef DTL_NET_FRAME_H
#define DTL_NET_FRAME_H

#include <stddef.h>
#include <stdint.h>

#include "core/err.h"

/*
 * net/frame -- length-prefixed message framing over a byte stream.
 *
 * A transport delivers a stream of frames, each a 4-byte little-endian length
 * followed by that many payload bytes. Bytes arrive in transport-sized reads
 * that split and merge frames arbitrarily, so the framer holds a growable
 * assembly buffer and emits each complete frame's payload once, in order.
 *
 * The framer owns one heap buffer that holds the bytes of the frame currently
 * being assembled. It grows to fit the largest frame seen and is reused between
 * frames; a frame larger than DTL_FRAME_MAX is rejected before any allocation,
 * so a hostile length prefix costs nothing.
 *
 * The payload handed to the callback points into the assembly buffer and is
 * valid for the duration of that callback; a consumer that needs it afterward
 * copies it out. The next frame reuses the buffer.
 */

/* Largest frame payload accepted (16 MiB); a larger prefix is DTL_ERR_RANGE. */
#define DTL_FRAME_MAX (16u * 1024u * 1024u)

/* Bytes in the length prefix. */
#define DTL_FRAME_PREFIX 4u

typedef struct dtl_frame_event {
    const uint8_t *payload;  /* frame_len bytes in the assembly buffer       */
    size_t         len;
    size_t         index;    /* 0-based frame ordinal                        */
} dtl_frame_event;

/* Return DTL_OK to continue; any other code aborts the push with that code. */
typedef dtl_err (*dtl_frame_fn)(const dtl_frame_event *ev, void *user);

typedef enum dtl_frame_state {
    DTL_FRAME_WANT_PREFIX = 0, /* accumulating the 4-byte length             */
    DTL_FRAME_WANT_PAYLOAD     /* length known, accumulating payload         */
} dtl_frame_state;

typedef struct dtl_framer {
    dtl_frame_fn     on_frame;
    void            *user;

    dtl_frame_state  state;

    /* Prefix accumulator, for a length that straddles a read boundary. */
    uint8_t          prefix[DTL_FRAME_PREFIX];
    unsigned         prefix_len;

    /* Assembly buffer for the current frame's payload. */
    uint8_t         *buf;
    size_t           buf_cap;
    size_t           have;    /* payload bytes accumulated so far            */
    uint32_t         frame_len;/* declared length of the current frame       */

    size_t           index;   /* frames emitted                             */
} dtl_framer;

/* dtl_framer_init -- prepare an empty framer. No buffer until the first frame. */
void dtl_framer_init(dtl_framer *f, dtl_frame_fn on_frame, void *user);

/*
 * dtl_framer_push -- consume one transport read. Emits every frame that
 * completes within it and retains any trailing partial frame. Returns DTL_OK,
 * the callback's code if it aborted, DTL_ERR_RANGE for an over-length frame, or
 * DTL_ERR_OOM.
 */
dtl_err dtl_framer_push(dtl_framer *f, const uint8_t *data, size_t len);

/*
 * dtl_framer_finish -- assert the stream ended on a frame boundary. Returns
 * DTL_OK when nothing is half-assembled, else DTL_ERR_TRUNCATED.
 */
dtl_err dtl_framer_finish(const dtl_framer *f);

/*
 * dtl_framer_trim -- shrink the assembly buffer down to `max` bytes to cap idle
 * memory after a large frame. A no-op if the buffer is already <= max. Safe to
 * call between frames (not while one is partially assembled).
 */
void dtl_framer_trim(dtl_framer *f, size_t max);

/* dtl_framer_free -- release the assembly buffer. */
void dtl_framer_free(dtl_framer *f);

#endif /* DTL_NET_FRAME_H */
