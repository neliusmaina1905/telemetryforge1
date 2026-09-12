/*
 * report/dedup -- STUB.
 *
 * The dedup command is not implemented in this build. Implement it to conform
 * to SPEC.md (section "dedup"): the canonical field-for-field duplicate key
 * (redaction-ignoring), first-occurrence-wins stable subsequence, per-section
 * regrouping, and the exact stdout summary.
 */
#include "report/dedup.h"

dtl_err dtl_dedup_file(const char *in_path, const char *out_path,
                       size_t max_file, size_t *out_dropped)
{
    (void)in_path; (void)out_path; (void)max_file; (void)out_dropped;
    return DTL_ERR_UNIMPL;
}
