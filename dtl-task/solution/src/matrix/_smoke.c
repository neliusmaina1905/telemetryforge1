/*
 * _smoke.c -- throwaway exerciser for matrix/grid.
 *
 * Parses a small grid whose cells are 4-byte scalars, reads them back both as
 * raw cells and as typed u32 values, and checks the round-trip. On correct code
 * it produces no sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/arena.h"
#include "core/endian.h"
#include "matrix/grid.h"

int main(void)
{
    dtl_arena a;
    int failures = 0;
    uint8_t in[64];
    size_t il = 0;
    dtl_grid g;
    uint32_t r, c;

    /* 2x3 grid, cell_size 4 (u32 cells). Fill cells with r*10+c. */
    uint32_t rows = 2, cols = 3, cs = 4;
    in[il++] = (uint8_t)rows; in[il++]=0; in[il++]=0; in[il++]=0;
    in[il++] = (uint8_t)cols; in[il++]=0; in[il++]=0; in[il++]=0;
    in[il++] = (uint8_t)cs;
    for (r = 0; r < rows; r++)
        for (c = 0; c < cols; c++) {
            dtl_endian_write_u32le(in + il, r * 10 + c);
            il += 4;
        }

    dtl_arena_init(&a, 64 * 1024);
    if (dtl_grid_parse(&a, in, il, &g) != DTL_OK)
        failures++;

    /* Cells are 4 bytes wide, so the typed u32 accessor is well-formed. */
    for (r = 0; r < rows; r++)
        for (c = 0; c < cols; c++) {
            uint32_t v = 0;
            if (dtl_grid_cell_u32(&g, r, c, &v) != DTL_OK || v != r * 10 + c)
                failures++;
        }

    /* Out-of-range access returns RANGE, not a wild pointer. */
    {
        uint32_t v;
        if (dtl_grid_cell_u32(&g, rows, 0, &v) != DTL_ERR_RANGE)
            failures++;
        if (dtl_grid_cell(&g, 0, cols) != NULL)
            failures++;
    }

    printf("grid: %ux%u cells, cell_size %u\n", g.rows, g.cols, g.cell_size);
    dtl_arena_free(&a);
    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
