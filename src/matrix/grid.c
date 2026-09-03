#include "matrix/grid.h"

#include <string.h>

#include "core/buf.h"
#include "core/endian.h"

dtl_err dtl_grid_parse(dtl_arena *a, const uint8_t *in, size_t in_len,
                       dtl_grid *out)
{
    dtl_buf b;
    uint32_t rows;
    uint32_t cols;
    uint8_t  cell_size;
    size_t   nbytes;
    uint8_t *cells;
    dtl_err  rc;

    if (a == NULL || out == NULL || (in == NULL && in_len != 0))
        return DTL_ERR_INVAL;

    dtl_buf_init(&b, in, in_len);

    if ((rc = dtl_buf_read_u32(&b, &rows)) != DTL_OK)
        return rc;
    if ((rc = dtl_buf_read_u32(&b, &cols)) != DTL_OK)
        return rc;
    if ((rc = dtl_buf_read_u8(&b, &cell_size)) != DTL_OK)
        return rc;

    if (rows > DTL_GRID_MAX_DIM || cols > DTL_GRID_MAX_DIM)
        return DTL_ERR_RANGE;
    if (cell_size == 0 || cell_size > DTL_GRID_MAX_CELL)
        return DTL_ERR_RANGE;

    nbytes = (size_t)rows * (size_t)cols * (size_t)cell_size;
    if (nbytes > DTL_GRID_MAX_BYTES)
        return DTL_ERR_RANGE;

    if ((size_t)nbytes > dtl_buf_remaining(&b))
        return DTL_ERR_TRUNCATED;

    cells = dtl_arena_alloc(a, nbytes ? nbytes : 1);
    if (cells == NULL)
        return DTL_ERR_OOM;
    if (nbytes != 0)
        memcpy(cells, b.p + b.pos, nbytes);

    out->rows = rows;
    out->cols = cols;
    out->cell_size = cell_size;
    out->cells = cells;
    out->nbytes = nbytes;
    return DTL_OK;
}

const uint8_t *dtl_grid_cell(const dtl_grid *g, uint32_t row, uint32_t col)
{
    size_t idx;

    if (g == NULL || row >= g->rows || col >= g->cols)
        return NULL;

    idx = ((size_t)row * g->cols + col) * g->cell_size;
    return g->cells + idx;
}

dtl_err dtl_grid_cell_u32(const dtl_grid *g, uint32_t row, uint32_t col,
                          uint32_t *out)
{
    const uint8_t *cell;

    if (g == NULL || out == NULL)
        return DTL_ERR_INVAL;

    cell = dtl_grid_cell(g, row, col);
    if (cell == NULL)
        return DTL_ERR_RANGE;

    /* Interpret the cell as a 4-byte little-endian scalar. */
    *out = dtl_endian_read_u32le(cell);
    return DTL_OK;
}
