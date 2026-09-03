#include "batch/queue.h"

#include <string.h>

#include "core/endian.h"

/* Initial job-vector capacity on first enqueue. */
#define DTL_BATCH_MIN 32u

dtl_err dtl_batch_init(dtl_batch *b, dtl_arena *a)
{
    if (b == NULL || a == NULL)
        return DTL_ERR_INVAL;
    memset(b, 0, sizeof(*b));
    b->a = a;
    b->phase = DTL_BATCH_REDACT;
    return DTL_OK;
}

/* Grow the job vector to hold at least one more job. */
static int dtl_batch_reserve(dtl_batch *b)
{
    size_t nc;
    dtl_batch_job *grown;

    if (b->count < b->cap)
        return 1;

    nc = b->cap ? b->cap * 2u : DTL_BATCH_MIN;
    if (nc > SIZE_MAX / sizeof(dtl_batch_job))
        return 0;
    grown = dtl_arena_alloc(b->a, nc * sizeof(dtl_batch_job));
    if (grown == NULL)
        return 0;
    if (b->count != 0)
        memcpy(grown, b->jobs, b->count * sizeof(dtl_batch_job));
    b->jobs = grown;
    b->cap = nc;
    return 1;
}

/*
 * Copy a record's variable-length payload into the queue so the job survives a
 * reset of the caller's arena. Fixed-layout records carry nothing here. On
 * return the job's record has its internal pointers rebased onto the owned
 * copy, and payload/payload_len describe that copy.
 */
static dtl_err dtl_batch_copy_payload(dtl_batch *b, dtl_batch_job *job)
{
    dtl_record *r = &job->rec;

    job->payload = NULL;
    job->payload_len = 0;

    switch (r->tag) {
    case DTL_REC_EVENT: {
        uint16_t n = r->u.event.payload_len;
        if (n != 0) {
            uint8_t *p = dtl_arena_alloc(b->a, n);
            if (p == NULL)
                return DTL_ERR_OOM;
            memcpy(p, r->u.event.payload, n);
            r->u.event.payload = p;
            job->payload = p;
            job->payload_len = n;
        }
        break;
    }
    case DTL_REC_DIAG: {
        uint16_t n = r->u.diag.blob_len;
        if (n != 0) {
            uint8_t *p = dtl_arena_alloc(b->a, n);
            if (p == NULL)
                return DTL_ERR_OOM;
            memcpy(p, r->u.diag.blob, n);
            r->u.diag.blob = p;
            job->payload = p;
            job->payload_len = n;
        }
        break;
    }
    case DTL_REC_LOG: {
        uint16_t n = r->u.log.msg_len;
        char *p = dtl_arena_alloc(b->a, (size_t)n + 1u);
        if (p == NULL)
            return DTL_ERR_OOM;
        if (n != 0)
            memcpy(p, r->u.log.msg, n);
        p[n] = '\0';
        r->u.log.msg = p;
        job->payload = (uint8_t *)p;
        job->payload_len = n;
        break;
    }
    case DTL_REC_KEYREF: {
        uint8_t n = r->u.keyref.label_len;
        char *p = dtl_arena_alloc(b->a, (size_t)n + 1u);
        if (p == NULL)
            return DTL_ERR_OOM;
        if (n != 0)
            memcpy(p, r->u.keyref.label, n);
        p[n] = '\0';
        r->u.keyref.label = p;
        job->payload = (uint8_t *)p;
        job->payload_len = n;
        break;
    }
    case DTL_REC_SENSOR: {
        uint8_t n = r->u.sensor.count;
        if (n != 0) {
            float *p = dtl_arena_alloc(b->a, (size_t)n * sizeof(float));
            if (p == NULL)
                return DTL_ERR_OOM;
            memcpy(p, r->u.sensor.samples, (size_t)n * sizeof(float));
            r->u.sensor.samples = p;
            job->payload = (uint8_t *)p;
            job->payload_len = (size_t)n * sizeof(float);
        }
        break;
    }
    case DTL_REC_CONFIG: {
        uint8_t n = r->u.config.pair_count;
        if (n != 0) {
            /* The pairs array holds pointers into the caller's storage; copy
             * the array so the job owns the vector of pairs. */
            dtl_config_pair *pairs =
                dtl_arena_alloc(b->a, (size_t)n * sizeof(*pairs));
            if (pairs == NULL)
                return DTL_ERR_OOM;
            memcpy(pairs, r->u.config.pairs, (size_t)n * sizeof(*pairs));
            r->u.config.pairs = pairs;
            job->payload = (uint8_t *)pairs;
            job->payload_len = (size_t)n * sizeof(*pairs);
        }
        break;
    }
    default:
        break; /* fixed-layout record: nothing variable to copy */
    }

    return DTL_OK;
}

dtl_err dtl_batch_enqueue(dtl_batch *b, const dtl_record *rec)
{
    dtl_batch_job *job;
    dtl_err rc;

    if (b == NULL || rec == NULL)
        return DTL_ERR_INVAL;
    if (!dtl_batch_reserve(b))
        return DTL_ERR_OOM;

    job = &b->jobs[b->count];
    memset(job, 0, sizeof(*job));
    job->rec = *rec;              /* shallow copy of the tagged union */

    rc = dtl_batch_copy_payload(b, job);
    if (rc != DTL_OK)
        return rc;

    b->count++;
    return DTL_OK;
}

dtl_err dtl_batch_run(dtl_batch *b, dtl_batch_phase phase,
                      dtl_batch_fn fn, void *user)
{
    size_t i;

    if (b == NULL || fn == NULL || phase >= DTL_BATCH_PHASE_COUNT)
        return DTL_ERR_INVAL;
    if (phase != b->phase)
        return DTL_ERR_INVAL; /* phases run in order */

    b->drained = 0;
    for (i = 0; i < b->count; i++) {
        dtl_batch_job *job = &b->jobs[i];
        dtl_err rc = fn(job, user);
        if (rc != DTL_OK)
            return rc;
        job->done[phase] = 1;
        b->drained++;
    }

    if (b->phase + 1 < DTL_BATCH_PHASE_COUNT)
        b->phase++;
    return DTL_OK;
}

/* Rebase one survivor's record payload pointer onto its packed bytes. */
static void dtl_batch_rebase(dtl_batch_job *job, uint8_t *packed)
{
    switch (job->rec.tag) {
    case DTL_REC_EVENT:  job->rec.u.event.payload = packed; break;
    case DTL_REC_DIAG:   job->rec.u.diag.blob = packed; break;
    case DTL_REC_LOG:    job->rec.u.log.msg = (const char *)packed; break;
    case DTL_REC_KEYREF: job->rec.u.keyref.label = (const char *)packed; break;
    case DTL_REC_SENSOR: job->rec.u.sensor.samples = (float *)packed; break;
    case DTL_REC_CONFIG: job->rec.u.config.pairs =
                             (dtl_config_pair *)packed; break;
    default: break;
    }
    job->payload = packed;
}

size_t dtl_batch_compact(dtl_batch *b)
{
    size_t total = 0;
    size_t i;
    size_t w = 0;
    size_t cursor = 0;
    uint8_t *packed;

    if (b == NULL)
        return 0;

    /* Total payload bytes across the jobs that survive. */
    for (i = 0; i < b->count; i++)
        if (b->jobs[i].score >= 0)
            total += b->jobs[i].payload_len;

    packed = total ? dtl_arena_alloc(b->a, total) : NULL;

    for (i = 0; i < b->count; i++) {
        dtl_batch_job *job = &b->jobs[i];

        /* REDACT flags each job it keeps; an unflagged job was dropped. */
        if (!job->done[DTL_BATCH_REDACT])
            continue;

        if (job->payload_len != 0) {
            memcpy(packed + cursor, job->payload, job->payload_len);
            dtl_batch_rebase(job, packed + cursor);
            cursor += job->payload_len;
        }

        b->jobs[w++] = *job;
    }

    b->count = w;
    return w;
}

void dtl_batch_reset(dtl_batch *b)
{
    b->count = 0;
    b->phase = DTL_BATCH_REDACT;
    b->drained = 0;
    /* Allocations are retained for reuse; the arena owns their storage. */
}

void dtl_batch_free(dtl_batch *b)
{
    b->jobs = NULL;
    b->count = 0;
    b->cap = 0;
}
