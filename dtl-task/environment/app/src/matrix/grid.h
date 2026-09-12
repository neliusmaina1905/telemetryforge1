#ifndef DTL_MATRIX_GRID_H
#define DTL_MATRIX_GRID_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"

/*
 * matrix/grid -- a dense 2D telemetry grid parsed from a sized header.
 *
 * Some sections carry a rectangular sample grid: a small header giving the
 * dimensions, then row-major cell data. This module parses that header,
 * allocates the backing store, and fills it from the input, exposing simple
 * row/cell accessors.
 *
 * Wire layout, little-endian:
 *
 *   rows       u32
 *   cols       u32
 *   cell_size  u8      bytes per cell (1..64)
 *   cells      rows * cols * cell_size bytes, row-major
 *
 * The dimensions are attacker-controlled, so the byte count rows*cols*cell_size
 * must be computed without overflow before it is used to size the allocation or
 * bound the copy.
 */

/* Caps on the parsed dimensions. A generous per-axis cap keeps large sparse
 * grids parseable; the total-bytes cap is what actually bounds the store. */
#define DTL_GRID_MAX_DIM   (1u << 20) /* per-axis cap (1,048,576)            */
#define DTL_GRID_MAX_CELL  64u        /* bytes per cell cap                  */
#define DTL_GRID_MAX_BYTES (64u * 1024u * 1024u) /* total store cap          */

typedef struct dtl_grid {
    uint32_t rows;
    uint32_t cols;
    uint8_t  cell_size;
    uint8_t *cells;     /* rows*cols*cell_size bytes, arena-owned            */
    size_t   nbytes;    /* size of cells                                     */
} dtl_grid;

/*
 * dtl_grid_parse -- parse a grid from in[0..in_len) into an arena-backed store.
 * Fills *out. Returns DTL_ERR_TRUNCATED (input too short), DTL_ERR_RANGE (a
 * dimension over its cap or the byte count over the total cap), or DTL_ERR_OOM.
 */
dtl_err dtl_grid_parse(dtl_arena *a, const uint8_t *in, size_t in_len,
                       dtl_grid *out);

/*
 * dtl_grid_cell -- pointer to cell (row, col), or NULL if out of range. The
 * cell is cell_size bytes.
 */
const uint8_t *dtl_grid_cell(const dtl_grid *g, uint32_t row, uint32_t col);

/*
 * dtl_grid_cell_u32 -- read cell (row, col) as a little-endian u32 through
 * *out. Returns DTL_ERR_RANGE if (row, col) is out of range. Intended for
 * grids whose cells are 4-byte scalars.
 */
dtl_err dtl_grid_cell_u32(const dtl_grid *g, uint32_t row, uint32_t col,
                          uint32_t *out);


#endif /* DTL_MATRIX_GRID_H */
