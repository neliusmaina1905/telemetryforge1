/*
 * _smoke.c -- throwaway exerciser for the stream module.
 *
 * Drives the feed at a range of chunk sizes so items complete by each of the
 * three routes (whole, spanned, split header), then runs the same bytes
 * through a session to check that framing and typed parsing agree on the
 * record count. On correct code it produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/arena.h"
#include "stream/feed.h"
#include "stream/session.h"
#include "stream/reassemble.h"

/* A link receive buffer is owned by the reader and outlives the transfer. */
static uint8_t rx[8192];

static size_t build_stream(uint8_t *out)
{
    size_t o = 0;
    int i;

    for (i = 0; i < 24; i++) {
        /* HEARTBEAT: u32 uptime, u32 seq */
        out[o++] = 0x10;
        out[o++] = 8;
        out[o++] = 0;
        memset(out + o, 0, 8);
        out[o + 0] = (uint8_t)i;
        out[o + 4] = (uint8_t)(i + 1);
        o += 8;

        /* LOG: severity, u16 len, msg */
        {
            const char *msg = "link-up";
            size_t n = strlen(msg);
            out[o++] = 0x17;
            out[o++] = (uint8_t)(n + 3);
            out[o++] = 0;
            out[o++] = 6;
            out[o++] = (uint8_t)n;
            out[o++] = 0;
            memcpy(out + o, msg, n);
            o += n;
        }
    }
    return o;
}

static dtl_err tally(const dtl_feed_event *ev, void *user)
{
    size_t *n = user;
    (void)ev;
    (*n)++;
    return DTL_OK;
}

static dtl_err tally_reasm(const dtl_reasm_event *ev, void *user)
{
    size_t *n = user;
    *n += ev->len;
    return DTL_OK;
}

int main(void)
{
    size_t total = build_stream(rx);
    size_t csize;
    int failures = 0;

    printf("stream: %zu bytes, 48 items\n", total);

    /* --- feed at every chunk size that matters ---------------------------- */
    for (csize = 1; csize <= 64; csize++) {
        dtl_feed f;
        size_t seen = 0;
        size_t off = 0;

        dtl_feed_init(&f, tally, &seen);
        while (off < total) {
            size_t want = total - off < csize ? total - off : csize;
            size_t got = 0;
            if (dtl_feed_push(&f, rx + off, want, &got) != DTL_OK) {
                printf("feed: push failed at chunk size %zu\n", csize);
                failures++;
                break;
            }
            if (got == 0)
                break;
            off += got;
        }
        if (seen != 48 || dtl_feed_finish(&f) != DTL_OK) {
            printf("feed: chunk=%zu items=%zu (want 48)\n", csize, seen);
            failures++;
        }
        dtl_feed_free(&f);
    }
    printf("feed: chunk sizes 1..64 %s\n", failures ? "FAILED" : "ok");

    /* --- session over the same bytes -------------------------------------- */
    {
        dtl_arena a;
        dtl_session s;
        size_t off = 0;

        dtl_arena_init(&a, 64 * 1024);
        dtl_session_init(&s, &a);

        /* The receive buffer is static and outlives every burst, which is the
         * ownership shape a link reader has. Each transfer is closed with a
         * mark, so a burst never outlives the chunk that carried it. */
        while (off < total) {
            size_t want = total - off < 40 ? total - off : 40;
            if (dtl_session_push(&s, rx + off, want) != DTL_OK) {
                printf("session: push failed\n");
                failures++;
                break;
            }
            off += want;
            dtl_session_mark(&s);
        }

        printf("session: records=%zu parse_errors=%zu framing_errors=%zu\n",
               s.rec_count, s.parse_errors, s.framing_errors);
        if (s.rec_count != 48)
            failures++;

        dtl_session_free(&s);
        dtl_arena_free(&a);
    }

    /* --- reassembler: deliver a stream out of order ----------------------- */
    {
        dtl_arena a;
        dtl_reasm r;
        static uint8_t src[4096];
        size_t got = 0;
        size_t i;
        /* window is a multiple of 8 (the on-wire MTU is always byte-padded). */
        const size_t WIN = 4096;

        for (i = 0; i < sizeof src; i++)
            src[i] = (uint8_t)(i * 7u + 1u);

        dtl_arena_init(&a, 128 * 1024);
        if (dtl_reasm_init(&r, &a, WIN, tally_reasm, &got) != DTL_OK)
            failures++;

        /* Feed 64-byte fragments in a shuffled order; every byte arrives once. */
        {
            size_t order[64];
            size_t n = sizeof src / 64;
            for (i = 0; i < n; i++) order[i] = i;
            /* deterministic shuffle */
            for (i = n; i > 1; i--) {
                size_t j = (i * 2654435761u) % i;
                size_t t = order[i - 1]; order[i - 1] = order[j]; order[j] = t;
            }
            for (i = 0; i < n; i++) {
                size_t off = order[i] * 64;
                if (dtl_reasm_insert(&r, off, src + off, 64) != DTL_OK)
                    failures++;
            }
        }

        printf("reasm: delivered=%zu of %zu missing=%zu\n",
               got, sizeof src, dtl_reasm_missing(&r));
        if (got != sizeof src)
            failures++;
        dtl_arena_free(&a);
    }

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
