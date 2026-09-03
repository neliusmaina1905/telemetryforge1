#ifndef DTL_SEEK_CURSOR_H
#define DTL_SEEK_CURSOR_H

#include <stddef.h>
#include <stdint.h>

#include "core/err.h"

/*
 * seek/cursor -- a seekable cursor over a record blob with relative jumps.
 *
 * Records in the blob can carry a jump: an offset to another record, expressed
 * as a SIGNED delta from the current position so a record can point forward to
 * its successor or backward to a shared prefix (a back-reference into an earlier
 * record). The cursor applies a delta and exposes the record at the new
 * position.
 *
 * Layout at each cursor position:
 *
 *   rec_len u16   length of this record's payload
 *   delta   i32   signed jump to the next position, relative to THIS position
 *   payload rec_len bytes
 *
 * A delta must keep the cursor within [0, blob_len]; a jump outside is rejected.
 * Forward and backward jumps are both legal so long as they land in range.
 */

typedef struct dtl_seek {
    const uint8_t *blob;
    size_t         blob_len;
    size_t         pos;      /* current cursor position                      */
} dtl_seek;

/* Header size at each position: rec_len(2) + delta(4). */
#define DTL_SEEK_HDR 6u

/* dtl_seek_init -- bind a cursor at position 0 of blob[0..len). */
void dtl_seek_init(dtl_seek *s, const uint8_t *blob, size_t len);

/*
 * dtl_seek_record -- read the record at the current position: sets *payload and
 * *rec_len to its payload view. Returns DTL_ERR_TRUNCATED if the header or
 * payload runs past the blob.
 */
dtl_err dtl_seek_record(const dtl_seek *s, const uint8_t **payload,
                        uint16_t *rec_len);

/*
 * dtl_seek_jump -- apply the current record's signed delta, moving the cursor to
 * the target position. Returns DTL_ERR_RANGE if the target falls outside the
 * blob, DTL_ERR_TRUNCATED if the current header is unreadable, else DTL_OK.
 */
dtl_err dtl_seek_jump(dtl_seek *s);

/* dtl_seek_pos -- the current cursor position. */
size_t dtl_seek_pos(const dtl_seek *s);

#endif /* DTL_SEEK_CURSOR_H */
