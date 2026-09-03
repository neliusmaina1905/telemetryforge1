#ifndef DTL_IO_JOURNAL_H
#define DTL_IO_JOURNAL_H

#include <stddef.h>
#include <stdint.h>

#include "core/err.h"

/*
 * io/journal -- an in-memory append log with ordered replay.
 *
 * The report tools stage a run of records before committing them; a journal is
 * that staging area. Each append copies a record's bytes into a single growable
 * backing buffer and remembers the byte range it occupies. Replay walks the
 * entries in append order and hands each one's bytes to a callback. A checkpoint
 * marks a position the log can be truncated back to, discarding everything
 * appended since.
 *
 * The backing buffer is one heap allocation that grows as entries are appended;
 * entry records store offsets into it, not pointers, so a growth reallocation
 * never invalidates an entry. Replay resolves an entry's offset against the
 * current buffer base at call time.
 *
 * Truncating to a checkpoint drops the entries above it and rewinds the buffer's
 * used length; the freed tail is reused by later appends. The backing buffer is
 * never shrunk, so a checkpoint/truncate cycle costs no allocation.
 */

typedef struct dtl_journal_entry {
    uint32_t offset;   /* byte offset of this entry's bytes in the buffer    */
    uint32_t len;      /* entry length in bytes                              */
    uint8_t  tag;      /* caller-defined record tag                          */
} dtl_journal_entry;

typedef struct dtl_journal {
    uint8_t            *buf;      /* backing byte buffer                      */
    size_t              used;     /* bytes in use                            */
    size_t              cap;      /* buffer capacity                         */

    dtl_journal_entry  *entries;  /* entry records, in append order          */
    size_t              count;
    size_t              ent_cap;

    size_t              checkpoint; /* entry count at the last checkpoint     */
} dtl_journal;

/* Replay callback: receives one entry's tag and its bytes. */
typedef dtl_err (*dtl_journal_fn)(uint8_t tag, const uint8_t *data, size_t len,
                                  void *user);

/* dtl_journal_init -- empty journal. No allocation until the first append. */
void dtl_journal_init(dtl_journal *j);

/*
 * dtl_journal_append -- copy len bytes under tag onto the log. Grows the backing
 * buffer and the entry array as needed. Returns DTL_OK or DTL_ERR_OOM.
 */
dtl_err dtl_journal_append(dtl_journal *j, uint8_t tag,
                           const uint8_t *data, size_t len);

/*
 * dtl_journal_replay -- invoke fn on every entry in append order. Returns the
 * first non-OK code fn returns, or DTL_OK.
 */
dtl_err dtl_journal_replay(const dtl_journal *j, dtl_journal_fn fn, void *user);

/*
 * dtl_journal_checkpoint -- mark the current end of the log. A later
 * dtl_journal_truncate returns here.
 */
void dtl_journal_checkpoint(dtl_journal *j);

/*
 * dtl_journal_truncate -- discard every entry appended since the last
 * checkpoint, rewinding the buffer's used length to the checkpoint position.
 */
void dtl_journal_truncate(dtl_journal *j);

/* dtl_journal_free -- release the backing buffer and entry array. */
void dtl_journal_free(dtl_journal *j);

#endif /* DTL_IO_JOURNAL_H */
