/*
 * _smoke.c -- throwaway exerciser for graph/depgraph.
 *
 * Builds a small DAG, topologically sorts it, and removes leaf nodes (nodes no
 * one depends on) before sorting again. On correct code it produces no
 * sanitizer reports.
 *
 * This file is deliberately temporary and will be removed once real tests exist.
 */
#include <stdint.h>
#include <stdio.h>
#include "graph/depgraph.h"

int main(void)
{
    dtl_depgraph g;
    int failures = 0;
    uint32_t out[16];
    size_t ol = 0;

    dtl_depgraph_init(&g);

    /* A diamond: 0 depends on 1 and 2; 1 and 2 depend on 3. */
    dtl_depgraph_edge(&g, 0, 1);
    dtl_depgraph_edge(&g, 0, 2);
    dtl_depgraph_edge(&g, 1, 3);
    dtl_depgraph_edge(&g, 2, 3);

    if (dtl_depgraph_toposort(&g, out, 16, &ol) != DTL_OK || ol != 4)
        failures++;
    printf("graph: sorted %zu nodes\n", ol);

    /* A cycle must be reported. */
    {
        dtl_depgraph c;
        uint32_t o2[8];
        size_t l2 = 0;
        dtl_depgraph_init(&c);
        dtl_depgraph_edge(&c, 10, 11);
        dtl_depgraph_edge(&c, 11, 10);
        if (dtl_depgraph_toposort(&c, o2, 8, &l2) != DTL_ERR_BADRECORD)
            failures++;
        dtl_depgraph_free(&c);
    }

    /* Remove the source node 0 (nothing depends on it), then re-sort. Removing a
     * node that no remaining node references exercises removal without a stale
     * edge either way. */
    dtl_depgraph_remove(&g, 0);
    if (dtl_depgraph_toposort(&g, out, 16, &ol) != DTL_OK || ol != 3)
        failures++;
    printf("graph: after remove sorted %zu nodes\n", ol);

    dtl_depgraph_free(&g);

    printf("smoke: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
