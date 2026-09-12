/*
 * report/topk -- STUB.
 *
 * The topk command is not implemented in this build. Implement it to conform
 * to SPEC.md (section "topk"): the rankable-field set, the stable descending
 * ordering with the earlier-wire-order tie-break, and the exact header/row
 * output format.
 */
#include "report/topk.h"

int dtl_topk_field_exists(const char *name)
{
    (void)name;
    return 0;
}

void dtl_topk_list_fields(FILE *out)
{
    (void)out;
}

dtl_err dtl_topk_file(const char *path, size_t max_file, const char *field,
                      size_t n, FILE *out)
{
    (void)path; (void)max_file; (void)field; (void)n; (void)out;
    return DTL_ERR_UNIMPL;
}
