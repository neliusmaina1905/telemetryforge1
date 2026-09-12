#ifndef DTL_MMAPV_VIEW_H
#define DTL_MMAPV_VIEW_H

#include <stddef.h>
#include <stdint.h>

#include "core/err.h"

/*
 * mmapv/view -- a record reader over a live, caller-owned buffer.
 *
 * Unlike the container decoder, which copies its input, this reader operates
 * directly over a buffer the caller may still be writing (a memory-mapped file
 * another writer appends to, a ring the producer advances). Records are read in
 * place; the reader is handed a "refresh" hook it calls to let the caller commit
 * pending bytes before a record is consumed, so a reader can follow a growing
 * file.
 *
 * Each record is:  len u16, then len payload bytes.
 *
 * Because the buffer is live, a length field must be read into a local and that
 * local -- never a re-read of the buffer -- used for both the bounds check and
 * the payload span, so a value validated once is the value used.
 */

/*
 * Refresh hook: called before each record is read, giving the caller a chance to
 * publish more bytes. It receives the reader's buffer base and current length
 * and returns the (possibly larger) length now valid.
 */
typedef size_t (*dtl_view_refresh_fn)(const uint8_t *base, size_t cur_len,
                                      void *user);

/* Per-record callback: receives one record's payload span. */
typedef dtl_err (*dtl_view_record_fn)(const uint8_t *payload, uint16_t len,
                                      void *user);

typedef struct dtl_view {
    const uint8_t      *base;    /* the live buffer                          */
    size_t              len;     /* bytes currently valid                    */
    dtl_view_refresh_fn refresh; /* optional; NULL to disable following      */
    dtl_view_record_fn  on_rec;  /* required                                 */
    void               *user;
} dtl_view;

/* dtl_view_init -- bind a reader to a live buffer and callbacks. */
void dtl_view_init(dtl_view *v, const uint8_t *base, size_t len,
                   dtl_view_refresh_fn refresh, dtl_view_record_fn on_rec,
                   void *user);

/*
 * dtl_view_run -- read records from the buffer in order, calling refresh before
 * each and on_rec for each complete record, until the valid length is exhausted
 * or a record runs past it. Returns DTL_OK, the callback's error, or
 * DTL_ERR_TRUNCATED if a record's declared length exceeds the buffer.
 */
dtl_err dtl_view_run(dtl_view *v);

#endif /* DTL_MMAPV_VIEW_H */
