/*
 * _smoke.c -- throwaway exerciser for seek/cursor.
 *
 * Walks a small blob of chained records using forward deltas and one in-range
 * backward delta, reading each record's payload. All deltas keep the cursor
 * within the blob, the well-formed case. On correct code it produces no
 * sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/endian.h"
#include "seek/cursor.h"

/* Write a record header (rec_len, delta) at out. */
static void put_hdr(uint8_t *out, uint16_t rec_len, int32_t delta)
{
    dtl_endian_write_u16le(out, rec_len);
    dtl_endian_write_u32le(out + 2, (uint32_t)delta);
}

int main(void)
{
    uint8_t blob[64];
    dtl_seek c;
    int failures = 0;
    const uint8_t *p;
    uint16_t rl;

    /* Record 0 at offset 0: payload 4 bytes, delta +10 (to offset 10). */
    put_hdr(blob + 0, 4, 10);
    memset(blob + 6, 0xA0, 4);
    /* Record 1 at offset 10: payload 4 bytes, delta -10 (back to offset 0). */
    put_hdr(blob + 10, 4, -10);
    memset(blob + 16, 0xB0, 4);
    /* Tail padding. */
    memset(blob + 20, 0, sizeof(blob) - 20);

    dtl_seek_init(&c, blob, sizeof blob);

    /* Read record 0. */
    if (dtl_seek_record(&c, &p, &rl) != DTL_OK || rl != 4 || p[0] != 0xA0)
        failures++;

    /* Jump forward to record 1 (offset 10). */
    if (dtl_seek_jump(&c) != DTL_OK || dtl_seek_pos(&c) != 10)
        failures++;
    if (dtl_seek_record(&c, &p, &rl) != DTL_OK || rl != 4 || p[0] != 0xB0)
        failures++;

    /* Jump backward, in range, to record 0 (offset 0). */
    if (dtl_seek_jump(&c) != DTL_OK || dtl_seek_pos(&c) != 0)
        failures++;
    if (dtl_seek_record(&c, &p, &rl) != DTL_OK || rl != 4)
        failures++;

    /* A jump landing exactly at blob_len is a valid end position. */
    put_hdr(blob + 0, 0, (int32_t)sizeof blob); /* delta to the very end */
    dtl_seek_init(&c, blob, sizeof blob);
    if (dtl_seek_jump(&c) != DTL_OK || dtl_seek_pos(&c) != sizeof blob)
        failures++;

    printf("seek: walked chained records, pos=%zu\n", dtl_seek_pos(&c));
    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
