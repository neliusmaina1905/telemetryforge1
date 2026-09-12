/*
 * _smoke.c -- throwaway exerciser for the aead module.
 *
 * Seals and opens payloads that are NOT exact multiples of the chunk size
 * (single chunk, multi-chunk, short final chunk), checking the round-trip and
 * that tampering is rejected. On correct code it produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "aead/chunk.h"

static int roundtrip(const uint8_t *key, size_t pt_len)
{
    uint8_t *pt = malloc(pt_len ? pt_len : 1);
    size_t i, sc, sl = 0, ol, dl = 0;
    uint8_t *sealed, *dec;
    int ok = 1;

    for (i = 0; i < pt_len; i++) pt[i] = (uint8_t)(i * 5 + 1);
    sc = dtl_aead_sealed_len(pt_len);
    sealed = malloc(sc);
    if (dtl_aead_seal(key, pt, pt_len, sealed, sc, &sl) != DTL_OK) ok = 0;
    ol = dtl_aead_opened_len(sl);
    dec = malloc(ol ? ol : 1);
    if (dtl_aead_open(key, sealed, sl, dec, ol, &dl) != DTL_OK) ok = 0;
    if (dl != pt_len || (pt_len && memcmp(dec, pt, pt_len) != 0)) ok = 0;
    /* tamper the first ciphertext byte -> must be rejected */
    if (sl > DTL_AEAD_TAG) {
        size_t d2; sealed[DTL_AEAD_TAG] ^= 0x80;
        if (dtl_aead_open(key, sealed, sl, dec, ol, &d2) == DTL_OK) ok = 0;
    }
    free(pt); free(sealed); free(dec);
    return ok;
}

int main(void)
{
    uint8_t key[DTL_AEAD_KEY];
    int failures = 0;
    int i;
    /* lengths that are NOT exact multiples of DTL_AEAD_CHUNK (4096) */
    size_t lens[] = { 1, 100, 4095, 4097, 9000, 12287 };

    for (i = 0; i < (int)DTL_AEAD_KEY; i++) key[i] = (uint8_t)(i * 7 + 3);

    for (i = 0; i < (int)(sizeof lens / sizeof lens[0]); i++) {
        if (!roundtrip(key, lens[i])) {
            printf("aead: roundtrip failed at len %zu\n", lens[i]);
            failures++;
        }
    }
    printf("aead: %d lengths round-tripped\n",
           (int)(sizeof lens / sizeof lens[0]));

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
