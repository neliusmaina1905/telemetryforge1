#ifndef DTL_UNPACK_DICT_H
#define DTL_UNPACK_DICT_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"

/*
 * unpack/dict -- a self-describing dictionary expander.
 *
 * This is a decode-only transform from one buffer to a fresh one, distinct from
 * the codec registry's dict codec: it carries an explicit output-size header so
 * the whole output can be sized in one allocation before expansion, and the two
 * ends -- reading the packed input, writing the expanded output -- are coupled
 * only through that projected size.
 *
 * Packed layout, little-endian:
 *
 *   out_size   u32     total expanded length the producer promises
 *   entry_cnt  u16     number of dictionary entries
 *   entries    entry_cnt x { plen u8, phrase[plen] }
 *   tokens     stream of u16 ids until end of input; each id < entry_cnt and
 *              expands to that entry's phrase
 *
 * dtl_unpack expands the token stream into an arena buffer of exactly out_size
 * bytes. A token id out of range, a table or token running past the input, or a
 * total expansion disagreeing with out_size is rejected.
 */

/* Upper bound on the promised output size (16 MiB), matching the codec cap. */
#define DTL_UNPACK_MAX_OUT (16u * 1024u * 1024u)

/*
 * dtl_unpack -- expand the packed input in[0..in_len) into a fresh arena buffer.
 * On success sets *out to the expanded bytes and *out_len to their count
 * (== the header's out_size). Returns DTL_ERR_TRUNCATED (input ends early),
 * DTL_ERR_BADRECORD (token id out of range), DTL_ERR_RANGE (out_size over the
 * cap or the expansion disagreeing with it), or DTL_ERR_OOM.
 */
dtl_err dtl_unpack(dtl_arena *a, const uint8_t *in, size_t in_len,
                   uint8_t **out, size_t *out_len);

#endif /* DTL_UNPACK_DICT_H */
