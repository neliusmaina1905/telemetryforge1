#ifndef DTL_ALIGN_READ_H
#define DTL_ALIGN_READ_H
#include <stddef.h>
#include <stdint.h>
#include "core/err.h"
/*
 * align/read -- typed field reads from a record at declared offsets.
 *
 * A record schema names fields by (offset, type). This reader resolves a field
 * to its value. Scalar fields are read with the endian helpers (byte-wise, so
 * alignment-agnostic); a fast path exists for aligned bulk reads of a f64 array,
 * which requires the array offset to be 8-byte aligned within the record.
 */
dtl_err dtl_align_read_u32(const uint8_t *rec, size_t rec_len, size_t off,
                           uint32_t *out);
/*
 * dtl_align_read_f64_at -- read the i-th double from a packed f64 array that
 * begins at byte offset `arr_off` in the record. The array offset must be
 * 8-aligned so the read is well-defined; a misaligned array is rejected.
 */
dtl_err dtl_align_read_f64_at(const uint8_t *rec, size_t rec_len, size_t arr_off,
                              size_t i, double *out);
#endif
