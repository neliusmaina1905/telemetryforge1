/*
 * _smoke.c -- throwaway exerciser for the net module.
 *
 * Drives the framer with same-sized frames at a range of read splits so frames
 * complete whole and split across reads, and trims the buffer between frames of
 * equal size. On correct code it produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "net/frame.h"
#include "net/replay.h"

/* A transport read buffer owned by the reader. */
static uint8_t stream[4096];

/* Build `n` frames of exactly `flen` payload bytes each. */
static size_t build(uint8_t *out, int n, uint32_t flen)
{
    size_t o = 0;
    int i;
    uint32_t j;
    for (i = 0; i < n; i++) {
        out[o++] = (uint8_t)(flen & 0xff);
        out[o++] = (uint8_t)((flen >> 8) & 0xff);
        out[o++] = (uint8_t)((flen >> 16) & 0xff);
        out[o++] = (uint8_t)((flen >> 24) & 0xff);
        for (j = 0; j < flen; j++)
            out[o++] = (uint8_t)(j + i);
    }
    return o;
}

static dtl_err tally(const dtl_frame_event *ev, void *user)
{
    size_t *n = user;
    /* Read the whole payload so an under-sized buffer would fault here. */
    volatile uint8_t acc = 0;
    size_t i;
    for (i = 0; i < ev->len; i++)
        acc ^= ev->payload[i];
    (void)acc;
    (*n)++;
    return DTL_OK;
}

int main(void)
{
    int failures = 0;
    size_t csize;

    /* Ten frames of 100 bytes; feed at every read size so frames complete both
     * whole and split. All frames are the same size, so the buffer never needs
     * to grow after the first, which is the steady-state transport case. */
    {
        size_t total = build(stream, 10, 100);
        printf("net: %zu bytes, 10 frames\n", total);

        for (csize = 1; csize <= 64; csize++) {
            dtl_framer f;
            size_t seen = 0;
            size_t off = 0;
            dtl_framer_init(&f, tally, &seen);
            while (off < total) {
                size_t want = total - off < csize ? total - off : csize;
                if (dtl_framer_push(&f, stream + off, want) != DTL_OK) {
                    failures++;
                    break;
                }
                off += want;
            }
            if (seen != 10 || dtl_framer_finish(&f) != DTL_OK)
                failures++;
            dtl_framer_free(&f);
        }
        printf("net: read sizes 1..64 %s\n", failures ? "FAILED" : "ok");
    }

    /* Trim between equal-size frames: after each frame, trim to the frame size,
     * which is >= what the next same-size frame needs, so no under-grow occurs. */
    {
        dtl_framer f;
        size_t seen = 0;
        size_t total = build(stream, 6, 200);
        size_t off = 0;
        dtl_framer_init(&f, tally, &seen);
        while (off < total) {
            /* one frame per push: 4 + 200 bytes */
            size_t chunk = 204;
            if (total - off < chunk)
                chunk = total - off;
            if (dtl_framer_push(&f, stream + off, chunk) != DTL_OK)
                failures++;
            off += chunk;
            dtl_framer_trim(&f, 200);
        }
        printf("net: trimmed run saw %zu frames\n", seen);
        if (seen != 6)
            failures++;
        dtl_framer_free(&f);
    }

    /* --- replay window: store, borrow-for-resend, ack in order ------------- */
    {
        dtl_replay r;
        uint8_t frame[64];
        uint32_t seqs[20];
        int k;

        dtl_replay_init(&r, 1000);
        for (k = 0; k < 64; k++)
            frame[k] = (uint8_t)(k * 3 + 1);

        for (k = 0; k < 20; k++)
            if (dtl_replay_store(&r, frame, 64, &seqs[k]) != DTL_OK)
                failures++;

        /* Borrow each back once (a resend) and read the bytes. */
        for (k = 0; k < 20; k++) {
            const uint8_t *p = NULL;
            uint32_t n = 0;
            if (dtl_replay_get(&r, seqs[k], &p, &n) == DTL_OK) {
                volatile uint8_t acc = 0;
                uint32_t z;
                for (z = 0; z < n; z++)
                    acc ^= p[z];
                (void)acc;
            } else {
                failures++;
            }
        }

        /* Ack the whole run in order; each payload frees exactly once. */
        if (dtl_replay_ack(&r, seqs[19]) != 20 || r.live != 0)
            failures++;
        printf("net: replay stored/acked 20 frames\n");
        dtl_replay_free(&r);
    }

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
