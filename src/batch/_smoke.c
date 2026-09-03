/*
 * _smoke.c -- throwaway exerciser for the batch module.
 *
 * Enqueues a mix of fixed and variable records, runs all three phases, and
 * compacts a batch where every job is kept, checking the surviving records
 * still read back correctly after the payloads are packed. On correct code it
 * produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/arena.h"
#include "batch/queue.h"

/* REDACT: keep everything (score >= 0). */
static dtl_err phase_redact(dtl_batch_job *job, void *user)
{
    (void)user;
    job->score = 0;
    return DTL_OK;
}

/* SCORE: rank by tag, arbitrary but deterministic. */
static dtl_err phase_score(dtl_batch_job *job, void *user)
{
    (void)user;
    job->score = (int32_t)job->rec.tag;
    return DTL_OK;
}

/* EMIT: read every payload back so a dangling copy would trip the sanitizer. */
static dtl_err phase_emit(dtl_batch_job *job, void *user)
{
    size_t *bytes = user;
    volatile uint8_t acc = 0;

    switch (job->rec.tag) {
    case DTL_REC_LOG: {
        size_t i;
        for (i = 0; i < job->rec.u.log.msg_len; i++)
            acc ^= (uint8_t)job->rec.u.log.msg[i];
        break;
    }
    case DTL_REC_EVENT: {
        size_t i;
        for (i = 0; i < job->rec.u.event.payload_len; i++)
            acc ^= job->rec.u.event.payload[i];
        break;
    }
    case DTL_REC_HEARTBEAT:
        acc ^= (uint8_t)job->rec.u.heartbeat.seq;
        break;
    default:
        break;
    }
    (void)acc;
    (*bytes)++;
    return DTL_OK;
}

int main(void)
{
    dtl_arena a;
    dtl_batch b;
    int failures = 0;
    size_t emitted = 0;
    int i;

    dtl_arena_init(&a, 128 * 1024);
    if (dtl_batch_init(&b, &a) != DTL_OK)
        failures++;

    /* A batch of logs and heartbeats. The payload source lives in the same
     * arena the queue copies into, which is the shape the report tools use:
     * enqueue takes an owned copy, so the job is self-contained. */
    for (i = 0; i < 40; i++) {
        dtl_record r;
        memset(&r, 0, sizeof r);
        if (i & 1) {
            char *msg = dtl_arena_alloc(&a, 24);
            int n = snprintf(msg, 24, "batch-log-%d", i);
            r.tag = DTL_REC_LOG;
            r.u.log.severity = 1;
            r.u.log.msg = msg;
            r.u.log.msg_len = (uint16_t)n;
        } else {
            r.tag = DTL_REC_HEARTBEAT;
            r.u.heartbeat.uptime_s = (uint32_t)i;
            r.u.heartbeat.seq = (uint32_t)(i + 1);
        }
        if (dtl_batch_enqueue(&b, &r) != DTL_OK)
            failures++;
    }

    printf("batch: enqueued %zu jobs\n", b.count);

    if (dtl_batch_run(&b, DTL_BATCH_REDACT, phase_redact, NULL) != DTL_OK)
        failures++;
    if (dtl_batch_run(&b, DTL_BATCH_SCORE, phase_score, NULL) != DTL_OK)
        failures++;

    /* Every job scored >= 0, so compaction keeps them all and packs their
     * payloads; then EMIT reads each packed payload back. */
    {
        size_t kept = dtl_batch_compact(&b);
        printf("batch: compacted, kept %zu\n", kept);
        if (kept != 40)
            failures++;
    }

    if (dtl_batch_run(&b, DTL_BATCH_EMIT, phase_emit, &emitted) != DTL_OK)
        failures++;
    printf("batch: emitted %zu\n", emitted);
    if (emitted != 40)
        failures++;

    dtl_batch_free(&b);
    dtl_arena_free(&a);

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
