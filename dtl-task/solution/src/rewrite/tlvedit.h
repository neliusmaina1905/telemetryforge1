#ifndef DTL_REWRITE_TLVEDIT_H
#define DTL_REWRITE_TLVEDIT_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"

/*
 * rewrite/tlvedit -- edit a TLV record stream in one pass.
 *
 * A section's decoded TLV stream sometimes needs light editing before re-encode:
 * dropping records of a given tag, or replacing a record's payload with a
 * shorter or longer one. tlvedit walks the input stream, applies an edit rule to
 * each record, and emits the surviving/edited records into a fresh output
 * buffer -- both allocated from the caller's arena.
 *
 * The input side parses (tag u8, len u16, val[len]) records; the output side
 * writes them back in the same framing, patching the length field when a
 * record's payload is replaced. The two sides are coupled through the patched
 * length: the output framing's length must match the bytes actually emitted, and
 * the total output size is projected from the input before writing.
 */

/* An edit decision for one record. */
typedef enum dtl_edit_op {
    DTL_EDIT_KEEP = 0,   /* emit the record unchanged                        */
    DTL_EDIT_DROP,       /* omit the record                                  */
    DTL_EDIT_REPLACE     /* emit with a new payload (repl / repl_len)        */
} dtl_edit_op;

typedef struct dtl_edit {
    dtl_edit_op    op;
    const uint8_t *repl;     /* REPLACE: new payload bytes                   */
    uint16_t       repl_len; /* REPLACE: new payload length                  */
} dtl_edit;

/*
 * Rule callback: decide what to do with the record (tag, val[0..len)). Fills
 * *edit. Returning non-OK aborts the rewrite with that code.
 */
typedef dtl_err (*dtl_edit_fn)(uint8_t tag, const uint8_t *val, uint16_t len,
                               dtl_edit *edit, void *user);

/*
 * dtl_tlvedit_run -- rewrite the TLV stream in[0..in_len) into an
 * arena-allocated buffer, applying `rule` to each record. On success sets *out
 * and *out_len. Returns DTL_ERR_TRUNCATED on a malformed input record,
 * DTL_ERR_RANGE if an edited record exceeds the TLV length field, or
 * DTL_ERR_OOM.
 */
dtl_err dtl_tlvedit_run(dtl_arena *a, const uint8_t *in, size_t in_len,
                        dtl_edit_fn rule, void *user,
                        uint8_t **out, size_t *out_len);

#endif /* DTL_REWRITE_TLVEDIT_H */
