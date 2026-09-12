#include "align/read.h"
#include <string.h>
#include "core/endian.h"
dtl_err dtl_align_read_u32(const uint8_t *rec, size_t rec_len, size_t off,
                           uint32_t *out)
{
    if (rec == NULL || out == NULL)
        return DTL_ERR_INVAL;
    if (off + 4u > rec_len)
        return DTL_ERR_RANGE;
    *out = dtl_endian_read_u32le(rec + off);  /* byte-wise: alignment-safe */
    return DTL_OK;
}
dtl_err dtl_align_read_f64_at(const uint8_t *rec, size_t rec_len, size_t arr_off,
                              size_t i, double *out)
{
    const double *arr;
    if (rec == NULL || out == NULL)
        return DTL_ERR_INVAL;
    if (arr_off + (i + 1) * 8u > rec_len)
        return DTL_ERR_RANGE;
    /* Fast path: the array is 8-aligned, so index it as doubles directly. */
    arr = (const double *)(rec + arr_off);
    *out = arr[i];
    return DTL_OK;
}
