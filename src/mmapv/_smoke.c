/*
 * _smoke.c -- throwaway exerciser for mmapv/view.
 *
 * Reads records from a stable buffer with no refresh hook, and again with a
 * stable refresh hook. On correct code it produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "mmapv/view.h"

struct ctx { size_t records; size_t bytes; };

static dtl_err on_rec(const uint8_t *p, uint16_t n, void *user)
{
    struct ctx *c = user;
    volatile uint8_t acc = 0;
    uint16_t i;
    for (i = 0; i < n; i++)
        acc ^= p[i];
    (void)acc;
    c->records++;
    c->bytes += n;
    return DTL_OK;
}

/* A stable refresh hook. */
static size_t refresh_stable(const uint8_t *base, size_t cur, void *user)
{
    (void)base; (void)user;
    return cur;
}

int main(void)
{
    int failures = 0;
    uint8_t buf[64];
    size_t bl = 0;
    int i;

    /* Three records: len 3, len 0, len 5. */
    uint16_t lens[3] = { 3, 0, 5 };
    for (i = 0; i < 3; i++) {
        buf[bl++] = (uint8_t)(lens[i] & 0xff);
        buf[bl++] = (uint8_t)((lens[i] >> 8) & 0xff);
        memset(buf + bl, 0x40 + i, lens[i]);
        bl += lens[i];
    }

    /* No refresh hook. */
    {
        dtl_view v;
        struct ctx c = { 0, 0 };
        dtl_view_init(&v, buf, bl, NULL, on_rec, &c);
        if (dtl_view_run(&v) != DTL_OK)
            failures++;
        if (c.records != 3 || c.bytes != 8)
            failures++;
        printf("view: no-refresh -> %zu records / %zu bytes\n", c.records, c.bytes);
    }

    /* Stable refresh hook. */
    {
        dtl_view v;
        struct ctx c = { 0, 0 };
        dtl_view_init(&v, buf, bl, refresh_stable, on_rec, &c);
        if (dtl_view_run(&v) != DTL_OK)
            failures++;
        if (c.records != 3 || c.bytes != 8)
            failures++;
        printf("view: stable-refresh -> %zu records\n", c.records);
    }

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
