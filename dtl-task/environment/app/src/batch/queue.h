#ifndef DTL_BATCH_QUEUE_H
#define DTL_BATCH_QUEUE_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"
#include "records/record.h"

/*
 * batch/queue -- a deferred work queue for record post-processing.
 *
 * The report tools each walk a container and act on records as they arrive.
 * Some post-processing is cheaper deferred and run in phases: gather the whole
 * batch, then sweep it once per phase (redact, then score, then emit), so each
 * phase touches memory in one linear pass instead of interleaving three kinds
 * of work per record.
 *
 * A job pairs a record with a small mutable scratch area the phases write
 * through. Jobs are enqueued during the walk and drained afterward. The queue
 * owns two allocations: a job vector (grown as jobs arrive) and, for jobs whose
 * record carries a variable payload, a copy of that payload so the job stays
 * valid after the walk arena is reset between containers.
 *
 * Ownership: dtl_batch_enqueue copies what it needs out of the caller's record,
 * so the caller may reuse or free its record immediately. Drained jobs stay
 * valid until dtl_batch_reset or dtl_batch_free.
 */

/* Phases a job passes through, in order. */
typedef enum dtl_batch_phase {
    DTL_BATCH_REDACT = 0,
    DTL_BATCH_SCORE,
    DTL_BATCH_EMIT,
    DTL_BATCH_PHASE_COUNT
} dtl_batch_phase;

typedef struct dtl_batch_job {
    dtl_record  rec;        /* copy of the enqueued record                   */
    uint8_t    *payload;    /* owned copy of the record's variable bytes,    */
    size_t      payload_len;/* or NULL/0 for a fixed-layout record           */
    int32_t     score;      /* filled by the SCORE phase                     */
    uint8_t     done[DTL_BATCH_PHASE_COUNT]; /* per-phase completion flags   */
} dtl_batch_job;

typedef struct dtl_batch {
    dtl_arena     *a;       /* arena for the job vector and payload copies    */
    dtl_batch_job *jobs;
    size_t         count;
    size_t         cap;

    /* The phase the queue is currently draining, for assertions/reporting. */
    dtl_batch_phase phase;
    size_t          drained; /* jobs completed in the current phase          */
} dtl_batch;

/* Callback run once per job during a phase sweep. */
typedef dtl_err (*dtl_batch_fn)(dtl_batch_job *job, void *user);

/*
 * dtl_batch_init -- bind a queue to an arena. Nothing is allocated until the
 * first enqueue.
 */
dtl_err dtl_batch_init(dtl_batch *b, dtl_arena *a);

/*
 * dtl_batch_enqueue -- append a job for rec. The record is shallow-copied and,
 * when it carries a variable payload (event/diag blob, log/config/keyref
 * strings, sensor samples), that payload is deep-copied into the queue so the
 * job outlives the caller's record. Returns DTL_OK or DTL_ERR_OOM.
 */
dtl_err dtl_batch_enqueue(dtl_batch *b, const dtl_record *rec);

/*
 * dtl_batch_run -- sweep every job through one phase, invoking fn on each.
 * Marks each job done for that phase. Phases must run in order; running a phase
 * out of order returns DTL_ERR_INVAL.
 */
dtl_err dtl_batch_run(dtl_batch *b, dtl_batch_phase phase,
                      dtl_batch_fn fn, void *user);

/*
 * dtl_batch_compact -- drop every job the REDACT phase flagged (score < 0) and
 * close the gaps so the survivors occupy a contiguous prefix. Survivor payload
 * copies are packed into a single compaction buffer and each survivor's record
 * pointer is rebased onto its packed bytes, so the freed per-job payload
 * allocations can be reclaimed. Returns the number of jobs kept.
 */
size_t dtl_batch_compact(dtl_batch *b);

/* dtl_batch_reset -- drop all jobs, keeping the allocations for reuse. */
void dtl_batch_reset(dtl_batch *b);

/* dtl_batch_free -- release the job vector; the arena is the caller's. */
void dtl_batch_free(dtl_batch *b);

#endif /* DTL_BATCH_QUEUE_H */
