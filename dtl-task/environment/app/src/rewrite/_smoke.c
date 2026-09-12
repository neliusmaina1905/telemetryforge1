/*
 * _smoke.c -- throwaway exerciser for rewrite/tlvedit.
 *
 * Rewrites a TLV stream with a deterministic, stateless rule that keeps some
 * records, drops others, and replaces one with an equal-or-longer payload, then
 * checks the output frames back cleanly. On correct code it produces no
 * sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/arena.h"
#include "core/endian.h"
#include "rewrite/tlvedit.h"

static const uint8_t g_repl[8] = { 0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7 };

/* Deterministic and stateless: same answer every call, no cross-pass drift.
 * Replacements are never shorter than the original framing needs, so the
 * two-pass projection and emission stay in lockstep. */
static dtl_err rule(uint8_t tag, const uint8_t *val, uint16_t len,
                    dtl_edit *edit, void *user)
{
    (void)val;
    (void)len;
    (void)user;
    if (tag == 0x20) {
        edit->op = DTL_EDIT_DROP;
    } else if (tag == 0x21) {
        edit->op = DTL_EDIT_REPLACE;
        edit->repl = g_repl;
        edit->repl_len = 8; /* fixed replacement payload */
    } else {
        edit->op = DTL_EDIT_KEEP;
    }
    return DTL_OK;
}

/* Count the records in a well-formed TLV buffer. */
static size_t count_records(const uint8_t *b, size_t n)
{
    size_t pos = 0, recs = 0;
    while (pos + 3u <= n) {
        uint16_t len = dtl_endian_read_u16le(b + pos + 1);
        pos += 3u + len;
        recs++;
    }
    return (pos == n) ? recs : (size_t)-1;
}

int main(void)
{
    dtl_arena a;
    int failures = 0;
    uint8_t in[64];
    size_t il = 0;
    uint8_t *out = NULL;
    size_t ol = 0;

    /* Build: KEEP (tag 1, len 3), DROP (tag 0x20, len 2),
     * REPLACE (0x21, len 8), KEEP (tag 2, len 4). */
    in[il++] = 1;  in[il++] = 3; in[il++] = 0; in[il++]=0xA0; in[il++]=0xA1; in[il++]=0xA2;
    in[il++] = 0x20; in[il++] = 2; in[il++] = 0; in[il++]=0xB0; in[il++]=0xB1;
    in[il++] = 0x21; in[il++] = 8; in[il++] = 0;
    { int k; for (k = 0; k < 8; k++) in[il++] = (uint8_t)(0xC0 + k); }
    in[il++] = 2;  in[il++] = 4; in[il++] = 0; in[il++]=0xD0; in[il++]=0xD1; in[il++]=0xD2; in[il++]=0xD3;

    dtl_arena_init(&a, 64 * 1024);
    if (dtl_tlvedit_run(&a, in, il, rule, NULL, &out, &ol) != DTL_OK)
        failures++;

    /* Expect: KEEP(3) + [drop] + REPLACE(8) + KEEP(4) = 3 records,
     * bytes = (3+3) + (3+8) + (3+4) = 24. */
    {
        size_t recs = count_records(out, ol);
        printf("tlvedit: out %zu bytes, %zu records\n", ol, recs);
        if (ol != 24 || recs != 3)
            failures++;
    }

    dtl_arena_free(&a);

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
