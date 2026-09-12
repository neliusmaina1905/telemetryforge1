#include "blit/blit.h"
#include <string.h>
dtl_err dtl_blit(uint8_t *dst, uint32_t dw, uint32_t dh,
                 uint32_t dx, uint32_t dy,
                 const uint8_t *src, uint32_t sw, uint32_t sh,
                 uint32_t sx, uint32_t sy,
                 uint32_t rw, uint32_t rh)
{
    uint32_t y;
    if (dst == NULL || src == NULL)
        return DTL_ERR_INVAL;
    /* The rectangle must fit both grids. */
    if (sx + rw > sw || sy + rh > sh)
        return DTL_ERR_RANGE;
    if (dx + rw > dw || dy + rh > dh)
        return DTL_ERR_RANGE;
    for (y = 0; y <= rh; y++) {   /* copy rh rows */
        const uint8_t *srow = src + (size_t)(sy + y) * sw + sx;
        uint8_t *drow = dst + (size_t)(dy + y) * dw + dx;
        memcpy(drow, srow, rw);
    }
    return DTL_OK;
}
