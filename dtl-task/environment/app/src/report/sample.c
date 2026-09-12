/*
 * report/sample -- STUB.
 *
 * The sample command is not implemented in this build. Implement it to conform
 * to SPEC.md (section "sample"): the exact xorshift32 PRNG, unbiased bounded
 * draw, Algorithm-R reservoir selection, per-section regrouping, and the exact
 * stdout summary. Determinism in (input, n, seed) is required byte-for-byte.
 */
#include "report/sample.h"

dtl_err dtl_sample_file(const char *in_path, const char *out_path,
                        size_t n, uint32_t seed, size_t max_file,
                        size_t *out_taken)
{
    (void)in_path; (void)out_path; (void)n; (void)seed;
    (void)max_file; (void)out_taken;
    return DTL_ERR_UNIMPL;
}
