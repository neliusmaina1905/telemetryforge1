#ifndef DTL_REF_INTERNER_H
#define DTL_REF_INTERNER_H

#include <stddef.h>
#include <stdint.h>

#include "core/err.h"

/*
 * ref/interner -- a reference-counted string interner.
 *
 * Repeated blobs (log message templates, config keys) are interned so identical
 * content is stored once and referred to by a small handle. Interning the same
 * bytes twice returns the same handle and shares the storage; each intern bumps
 * a reference count, each release drops it, and the storage is freed when the
 * count reaches zero. A handle is valid exactly while its referent is live.
 *
 * Handles are stable indices into an internal table; the table slot is reused
 * once its entry is freed. dtl_intern_get resolves a handle to its bytes and is
 * safe to call for any live handle.
 */

/* An opaque handle; 0 is the reserved "none" handle. */
typedef uint32_t dtl_handle;

#define DTL_HANDLE_NONE 0u

typedef struct dtl_intern_entry {
    uint8_t  *data;    /* owned copy of the interned bytes, or NULL if free  */
    uint32_t  len;
    uint32_t  refs;    /* live references; entry is freed at 0               */
    uint32_t  hash;    /* content hash, for lookup                          */
} dtl_intern_entry;

typedef struct dtl_interner {
    dtl_intern_entry *entries;  /* index 0 reserved; handles are 1-based     */
    size_t            count;    /* used slots (including freed holes)        */
    size_t            cap;
    size_t            live;     /* entries with refs > 0                     */
} dtl_interner;

/* dtl_interner_init -- empty interner. */
void dtl_interner_init(dtl_interner *in);

/*
 * dtl_intern -- intern data[0..len). Returns a handle (never DTL_HANDLE_NONE on
 * success) through *out and bumps its reference count; interning identical bytes
 * returns the existing handle with its count incremented. Returns DTL_ERR_OOM on
 * allocation failure.
 */
dtl_err dtl_intern(dtl_interner *in, const uint8_t *data, uint32_t len,
                   dtl_handle *out);

/*
 * dtl_intern_get -- resolve a live handle to its bytes through *p and *n.
 * Returns DTL_ERR_RANGE for DTL_HANDLE_NONE, an out-of-range handle, or a freed
 * slot.
 */
dtl_err dtl_intern_get(const dtl_interner *in, dtl_handle h,
                       const uint8_t **p, uint32_t *n);

/*
 * dtl_intern_release -- drop one reference to handle h. When the last reference
 * is dropped the storage is freed and the slot becomes reusable. Releasing
 * DTL_HANDLE_NONE or an already-free handle is a no-op.
 */
void dtl_intern_release(dtl_interner *in, dtl_handle h);

/* dtl_interner_free -- free every entry and the table. */
void dtl_interner_free(dtl_interner *in);

#endif /* DTL_REF_INTERNER_H */
