#ifndef DTL_CSTR_POOL_H
#define DTL_CSTR_POOL_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"

/*
 * cstr/pool -- a string table that is both length-prefixed and NUL-terminated.
 *
 * Some legacy feeds frame each string redundantly: a u16 length, then that many
 * bytes, then a NUL. The length lets a reader skip a string without scanning;
 * the NUL lets it hand the bytes straight to C string functions. The two
 * framings are meant to agree -- the NUL sits exactly at offset `length`.
 *
 * On-wire, the whole pool is:
 *
 *   count u16
 *   count times: len u16, bytes[len], NUL(0x00)
 *
 * dtl_cstr_pool_parse validates the framing and records each string's offset and
 * length. Two accessors expose the strings: dtl_cstr_at returns the (ptr,len)
 * view using the recorded length; dtl_cstr_cstr returns a NUL-terminated C
 * pointer for use with string.h.
 */

typedef struct dtl_cstr_ent {
    uint32_t offset;  /* byte offset of the string's bytes in the pool blob  */
    uint16_t len;     /* declared length (not counting the NUL)              */
} dtl_cstr_ent;

typedef struct dtl_cstr_pool {
    const uint8_t *blob;   /* the pool bytes (borrowed from the input)       */
    size_t         blob_len;
    dtl_cstr_ent  *ents;   /* arena-allocated entry table                    */
    uint16_t       count;
} dtl_cstr_pool;

/*
 * dtl_cstr_pool_parse -- parse a pool from in[0..in_len). Records entries into
 * the arena. Validates that each string's NUL sits at its declared length.
 * Returns DTL_ERR_TRUNCATED, DTL_ERR_BADRECORD (missing/mismatched NUL), or
 * DTL_OK.
 */
dtl_err dtl_cstr_pool_parse(dtl_arena *a, const uint8_t *in, size_t in_len,
                            dtl_cstr_pool *out);

/*
 * dtl_cstr_at -- (ptr, len) view of string i using its recorded length.
 * Returns DTL_ERR_RANGE if i is out of range.
 */
dtl_err dtl_cstr_at(const dtl_cstr_pool *p, uint16_t i,
                    const uint8_t **ptr, uint16_t *len);

/*
 * dtl_cstr_cstr -- NUL-terminated C pointer to string i, for string.h use.
 * Returns NULL if i is out of range.
 */
const char *dtl_cstr_cstr(const dtl_cstr_pool *p, uint16_t i);

#endif /* DTL_CSTR_POOL_H */
