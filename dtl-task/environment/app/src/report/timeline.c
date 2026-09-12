/*
 * report/timeline -- STUB.
 *
 * The timeline command is not implemented in this build. Implement it to
 * conform to SPEC.md (section "timeline"): heartbeat session tracking, gap
 * and ordering-anomaly detection over ordered uptimes, and the exact session
 * table / summary output.
 */
#include "report/timeline.h"

dtl_err dtl_timeline_build(const char *path, size_t max_file,
                           const dtl_timeline_options *opts, dtl_arena *a,
                           dtl_timeline *tl)
{
    (void)path; (void)max_file; (void)opts; (void)a; (void)tl;
    return DTL_ERR_UNIMPL;
}

void dtl_timeline_print(const dtl_timeline *tl,
                        const dtl_timeline_options *opts, FILE *out)
{
    (void)tl; (void)opts; (void)out;
}
