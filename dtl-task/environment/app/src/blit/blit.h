#ifndef DTL_BLIT_BLIT_H
#define DTL_BLIT_BLIT_H
#include <stddef.h>
#include <stdint.h>
#include "core/err.h"
/*
 * blit/blit -- copy a rectangular sub-region between two row-major byte grids.
 *
 * Used to extract a window of a telemetry grid into a smaller buffer. The source
 * is (sw x sh) with row stride sw; the destination is (dw x dh) with stride dw.
 * A (rw x rh) rectangle is copied from source (sx, sy) to destination (dx, dy).
 * All coordinates and extents are validated so neither grid is over-run.
 */
dtl_err dtl_blit(uint8_t *dst, uint32_t dw, uint32_t dh,
                 uint32_t dx, uint32_t dy,
                 const uint8_t *src, uint32_t sw, uint32_t sh,
                 uint32_t sx, uint32_t sy,
                 uint32_t rw, uint32_t rh);
#endif
