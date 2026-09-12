#ifndef DTL_AEAD_CHUNK_H
#define DTL_AEAD_CHUNK_H

#include <stddef.h>
#include <stdint.h>

#include "core/err.h"

/*
 * aead/chunk -- chunked authenticated encryption for large payloads.
 *
 * A whole container may be too large to encrypt in one pass, so it is split into
 * fixed-size chunks that are each sealed independently: every chunk gets a keyed
 * tag over its ciphertext and its index, so a reordered or truncated stream is
 * detected. This is a keystream-XOR cipher (the toolkit's ARX hash in counter
 * mode) plus the existing keyed MAC -- not a production AEAD, but the same
 * seal/open shape.
 *
 * On the wire each sealed chunk is:
 *     tag[DTL_AEAD_TAG]  MAC over (index || ciphertext)
 *     ct[chunk_len]      ciphertext, same length as the plaintext chunk
 *
 * seal writes ciphertext+tag for each DTL_AEAD_CHUNK-sized slice of the input;
 * a short final slice is sealed at its true length. open reverses it: it checks
 * each chunk's tag before releasing any plaintext, so forged ciphertext never
 * reaches the caller.
 *
 * Both directions operate out of a caller-provided output buffer whose required
 * size is reported by dtl_aead_sealed_len / dtl_aead_opened_len, so there is no
 * hidden allocation on the hot path.
 */

/* Plaintext bytes per chunk. */
#define DTL_AEAD_CHUNK 4096u

/* Per-chunk tag length. */
#define DTL_AEAD_TAG 32u

/* Key length. */
#define DTL_AEAD_KEY 32u

/*
 * dtl_aead_sealed_len -- bytes seal will write for a plaintext of pt_len:
 * one tag plus the chunk's ciphertext per chunk, final chunk short.
 */
size_t dtl_aead_sealed_len(size_t pt_len);

/*
 * dtl_aead_opened_len -- plaintext bytes open will produce from a sealed buffer
 * of sealed_len, or 0 if sealed_len is not a valid sealed length.
 */
size_t dtl_aead_opened_len(size_t sealed_len);

/*
 * dtl_aead_seal -- seal pt[0..pt_len) into out (cap out_cap) under key. Writes
 * the sealed length through *out_len. Returns DTL_ERR_RANGE if out_cap is too
 * small.
 */
dtl_err dtl_aead_seal(const uint8_t key[DTL_AEAD_KEY],
                      const uint8_t *pt, size_t pt_len,
                      uint8_t *out, size_t out_cap, size_t *out_len);

/*
 * dtl_aead_open -- open a sealed buffer into out (cap out_cap) under key. Every
 * chunk tag is verified first; on any mismatch returns DTL_ERR_BADRECORD and
 * writes nothing. Returns DTL_ERR_RANGE if out_cap is too small or the sealed
 * length is malformed.
 */
dtl_err dtl_aead_open(const uint8_t key[DTL_AEAD_KEY],
                      const uint8_t *sealed, size_t sealed_len,
                      uint8_t *out, size_t out_cap, size_t *out_len);

#endif /* DTL_AEAD_CHUNK_H */
