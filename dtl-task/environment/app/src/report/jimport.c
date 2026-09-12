/*
 * report/jimport -- STUB.
 *
 * The import-json command is not implemented in this build. Implement it to
 * conform to SPEC.md (section "import-json"): the hand-written JSON grammar
 * (value/string/number/array/object rules, escapes, depth limit), the record
 * schema per tag, and the canonical single-STORE-section container it writes.
 */
#include "report/jimport.h"

dtl_err dtl_import_json_memory(const uint8_t *data, size_t len, dtl_arena *a,
                               uint8_t **out_bytes, size_t *out_len,
                               size_t *out_records)
{
    (void)data; (void)len; (void)a; (void)out_bytes;
    (void)out_len; (void)out_records;
    return DTL_ERR_UNIMPL;
}

dtl_err dtl_import_json_file(const char *in_path, const char *out_path,
                             size_t max_file, size_t *out_records)
{
    (void)in_path; (void)out_path; (void)max_file; (void)out_records;
    return DTL_ERR_UNIMPL;
}
