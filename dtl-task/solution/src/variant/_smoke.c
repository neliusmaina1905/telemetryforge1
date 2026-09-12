/*
 * _smoke.c -- throwaway exerciser for variant/value.
 *
 * Decodes one value of each type against a blob table and reads each back
 * through the byte view, checking the kind and the bytes. On correct code it
 * produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "variant/value.h"

int main(void)
{
    static const uint8_t bd0[] = { 0x11, 0x22, 0x33 };
    dtl_blob blobs[1] = { { bd0, 3 } };
    int failures = 0;

    /* Stream: INT(7), FLT(1.5 bits), BYTES("hi"), REF(0). */
    uint8_t in[64];
    size_t il = 0;
    size_t pos = 0;
    dtl_value v;
    const uint8_t *p;
    size_t n;

    /* INT = 7 */
    in[il++] = DTL_VALUE_INT;
    { uint64_t x = 7; int k; for (k = 0; k < 8; k++) in[il++] = (uint8_t)(x >> (8*k)); }
    /* FLT: arbitrary 8 bytes */
    in[il++] = DTL_VALUE_FLT;
    { int k; for (k = 0; k < 8; k++) in[il++] = (uint8_t)(0x40 + k); }
    /* BYTES "hi" */
    in[il++] = DTL_VALUE_BYTES;
    in[il++] = 2; in[il++] = 0; in[il++] = 'h'; in[il++] = 'i';
    /* REF 0 */
    in[il++] = DTL_VALUE_REF;
    in[il++] = 0; in[il++] = 0;

    /* INT */
    if (dtl_value_decode(in, il, &pos, blobs, 1, &v) != DTL_OK || v.kind != DTL_VALUE_INT || v.u.i != 7)
        failures++;
    if (dtl_value_as_bytes(&v, &p, &n) != DTL_OK || n != 8)
        failures++;

    /* FLT */
    if (dtl_value_decode(in, il, &pos, blobs, 1, &v) != DTL_OK || v.kind != DTL_VALUE_FLT)
        failures++;
    if (dtl_value_as_bytes(&v, &p, &n) != DTL_OK || n != 8)
        failures++;

    /* BYTES */
    if (dtl_value_decode(in, il, &pos, blobs, 1, &v) != DTL_OK || v.kind != DTL_VALUE_BYTES)
        failures++;
    if (dtl_value_as_bytes(&v, &p, &n) != DTL_OK || n != 2 || memcmp(p, "hi", 2) != 0)
        failures++;

    /* REF */
    if (dtl_value_decode(in, il, &pos, blobs, 1, &v) != DTL_OK || v.kind != DTL_VALUE_REF)
        failures++;
    if (dtl_value_as_bytes(&v, &p, &n) != DTL_OK || n != 3 || memcmp(p, bd0, 3) != 0)
        failures++;

    printf("variant: decoded 4 values, pos=%zu of %zu\n", pos, il);
    if (pos != il)
        failures++;

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
