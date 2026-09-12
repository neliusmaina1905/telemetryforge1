#include "aead/chunk.h"

#include <string.h>

#include "core/endian.h"
#include "crypto/hash.h"

/* One sealed chunk on the wire: a tag then that chunk's ciphertext. */
#define DTL_AEAD_MIN_SEALED (DTL_AEAD_TAG) /* an empty final chunk still tags */

size_t dtl_aead_sealed_len(size_t pt_len)
{
    size_t chunks = (pt_len + DTL_AEAD_CHUNK - 1u) / DTL_AEAD_CHUNK;
    if (chunks == 0)
        chunks = 1; /* a zero-length payload still seals one empty chunk */
    return chunks * DTL_AEAD_TAG + pt_len;
}

size_t dtl_aead_opened_len(size_t sealed_len)
{
    /*
     * sealed = chunks*TAG + pt, with pt split into `chunks` pieces of CHUNK
     * except a short last one. Recover chunks from the tag overhead: each full
     * chunk contributes TAG + CHUNK sealed bytes; solve for the count.
     */
    size_t per_full = DTL_AEAD_TAG + DTL_AEAD_CHUNK;
    size_t full = sealed_len / per_full;
    size_t rem = sealed_len - full * per_full;

    if (rem == 0)
        /* An exact multiple ends on a chunk boundary; the final tag closes the
         * stream without adding plaintext. */
        return (full ? full - 1u : 0u) * DTL_AEAD_CHUNK;
    if (rem < DTL_AEAD_TAG)
        return 0; /* a partial chunk must carry at least its tag */
    return full * DTL_AEAD_CHUNK + (rem - DTL_AEAD_TAG);
}

/* Derive the keystream for chunk `index` into ks[0..len). */
static void dtl_aead_keystream(const uint8_t key[DTL_AEAD_KEY],
                               uint32_t index, uint8_t *ks, size_t len)
{
    size_t off = 0;
    uint32_t block = 0;

    while (off < len) {
        uint8_t seed[8];
        uint8_t out[32];
        size_t take;

        dtl_endian_write_u32le(seed, index);
        dtl_endian_write_u32le(seed + 4, block);
        dtl_hash_mac(key, DTL_AEAD_KEY, seed, sizeof seed, out);

        take = len - off < 32u ? len - off : 32u;
        memcpy(ks + off, out, take);
        off += take;
        block++;
    }
}

/* Tag over (index || ct[0..ct_len)). */
static void dtl_aead_tag(const uint8_t key[DTL_AEAD_KEY], uint32_t index,
                         const uint8_t *ct, size_t ct_len, uint8_t out[32])
{
    /* MAC input is a 4-byte index followed by the ciphertext; build it in a
     * small stack prefix plus the ciphertext via two hash calls is overkill, so
     * the caller stages index+ct contiguously. Here index is folded into the
     * key schedule by prepending it to the message through a scratch copy. */
    uint8_t seed[4];
    uint8_t keyed[DTL_AEAD_KEY + 4];

    dtl_endian_write_u32le(seed, index);
    memcpy(keyed, key, DTL_AEAD_KEY);
    memcpy(keyed + DTL_AEAD_KEY, seed, 4);
    dtl_hash_mac(keyed, sizeof keyed, ct, ct_len, out);
}

dtl_err dtl_aead_seal(const uint8_t key[DTL_AEAD_KEY],
                      const uint8_t *pt, size_t pt_len,
                      uint8_t *out, size_t out_cap, size_t *out_len)
{
    size_t need = dtl_aead_sealed_len(pt_len);
    size_t o = 0;
    size_t p = 0;
    uint32_t index = 0;

    if (key == NULL || out == NULL || out_len == NULL)
        return DTL_ERR_INVAL;
    if (pt == NULL && pt_len != 0)
        return DTL_ERR_INVAL;
    if (need > out_cap)
        return DTL_ERR_RANGE;

    do {
        size_t clen = pt_len - p < DTL_AEAD_CHUNK ? pt_len - p : DTL_AEAD_CHUNK;
        uint8_t ks[DTL_AEAD_CHUNK];
        uint8_t *tag_at = out + o;
        uint8_t *ct_at = out + o + DTL_AEAD_TAG;
        size_t i;

        /* Encrypt: ct = pt XOR keystream(index). */
        dtl_aead_keystream(key, index, ks, clen);
        for (i = 0; i < clen; i++)
            ct_at[i] = pt[p + i] ^ ks[i];

        /* Tag over (index || ct). */
        dtl_aead_tag(key, index, ct_at, clen, tag_at);

        o += DTL_AEAD_TAG + clen;
        p += clen;
        index++;
    } while (p < pt_len);

    *out_len = o;
    return DTL_OK;
}

dtl_err dtl_aead_open(const uint8_t key[DTL_AEAD_KEY],
                      const uint8_t *sealed, size_t sealed_len,
                      uint8_t *out, size_t out_cap, size_t *out_len)
{
    size_t opened = dtl_aead_opened_len(sealed_len);
    size_t s = 0;
    size_t o = 0;
    uint32_t index = 0;

    if (key == NULL || sealed == NULL || out == NULL || out_len == NULL)
        return DTL_ERR_INVAL;
    if (sealed_len < DTL_AEAD_TAG)
        return DTL_ERR_RANGE;
    if (opened > out_cap)
        return DTL_ERR_RANGE;

    /* Verify every chunk tag before releasing any plaintext. */
    {
        size_t vs = 0;
        uint32_t vi = 0;
        while (vs < sealed_len) {
            size_t remain = sealed_len - vs;
            size_t clen = remain - DTL_AEAD_TAG < DTL_AEAD_CHUNK
                        ? remain - DTL_AEAD_TAG : DTL_AEAD_CHUNK;
            const uint8_t *tag_at = sealed + vs;
            const uint8_t *ct_at = sealed + vs + DTL_AEAD_TAG;
            uint8_t want[32];

            dtl_aead_tag(key, vi, ct_at, clen, want);
            if (memcmp(want, tag_at, DTL_AEAD_TAG) != 0)
                return DTL_ERR_BADRECORD;

            vs += DTL_AEAD_TAG + clen;
            vi++;
        }
    }

    /* Decrypt each chunk. */
    while (s < sealed_len) {
        size_t remain = sealed_len - s;
        size_t clen = remain - DTL_AEAD_TAG < DTL_AEAD_CHUNK
                    ? remain - DTL_AEAD_TAG : DTL_AEAD_CHUNK;
        const uint8_t *ct_at = sealed + s + DTL_AEAD_TAG;
        uint8_t ks[DTL_AEAD_CHUNK];
        size_t i;

        dtl_aead_keystream(key, index, ks, clen);
        for (i = 0; i < clen; i++)
            out[o + i] = ct_at[i] ^ ks[i];

        s += DTL_AEAD_TAG + clen;
        o += clen;
        index++;
    }

    *out_len = o;
    return DTL_OK;
}
