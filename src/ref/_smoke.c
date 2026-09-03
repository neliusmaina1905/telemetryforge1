/*
 * _smoke.c -- throwaway exerciser for ref/interner.
 *
 * Interns several non-empty blobs (including duplicates to exercise sharing),
 * resolves them, and releases in balance so every allocation is freed exactly
 * once. On correct code it produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ref/interner.h"

int main(void)
{
    dtl_interner in;
    int failures = 0;
    dtl_handle h[5];
    const uint8_t *p;
    uint32_t n;

    dtl_interner_init(&in);

    /* Intern three distinct non-empty blobs; then intern two duplicates so the
     * shared-entry path bumps the count. */
    if (dtl_intern(&in, (const uint8_t *)"alpha", 5, &h[0]) != DTL_OK) failures++;
    if (dtl_intern(&in, (const uint8_t *)"beta",  4, &h[1]) != DTL_OK) failures++;
    if (dtl_intern(&in, (const uint8_t *)"gamma", 5, &h[2]) != DTL_OK) failures++;
    if (dtl_intern(&in, (const uint8_t *)"alpha", 5, &h[3]) != DTL_OK) failures++; /* dup of h0 */
    if (dtl_intern(&in, (const uint8_t *)"beta",  4, &h[4]) != DTL_OK) failures++; /* dup of h1 */

    /* Duplicates share handles. */
    if (h[3] != h[0] || h[4] != h[1])
        failures++;

    /* Resolve and check content. */
    if (dtl_intern_get(&in, h[0], &p, &n) != DTL_OK || n != 5 || memcmp(p, "alpha", 5) != 0)
        failures++;
    if (dtl_intern_get(&in, h[2], &p, &n) != DTL_OK || n != 5 || memcmp(p, "gamma", 5) != 0)
        failures++;

    printf("interner: %zu live entries\n", in.live);
    if (in.live != 3) /* alpha, beta, gamma */
        failures++;

    /* Release every reference. "alpha" and "beta" each have two refs (original +
     * dup), "gamma" one. Balanced releases free everything exactly once. */
    dtl_intern_release(&in, h[0]);
    dtl_intern_release(&in, h[3]); /* second alpha ref */
    dtl_intern_release(&in, h[1]);
    dtl_intern_release(&in, h[4]); /* second beta ref */
    dtl_intern_release(&in, h[2]);

    if (in.live != 0)
        failures++;

    /* A resolved-after-free handle is rejected, not a wild pointer. */
    if (dtl_intern_get(&in, h[0], &p, &n) != DTL_ERR_RANGE)
        failures++;

    printf("interner: after release %zu live\n", in.live);
    dtl_interner_free(&in);

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
