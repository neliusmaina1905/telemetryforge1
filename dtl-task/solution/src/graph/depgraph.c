#include "graph/depgraph.h"

#include <stdlib.h>
#include <string.h>

void dtl_depgraph_init(dtl_depgraph *g)
{
    memset(g, 0, sizeof(*g));
}

static dtl_dep_node *dtl_depgraph_find(const dtl_depgraph *g, uint32_t key)
{
    size_t i;
    for (i = 0; i < g->count; i++)
        if (g->nodes[i]->key == key)
            return g->nodes[i];
    return NULL;
}

/* Grow the graph's node table by one slot. */
static int dtl_depgraph_reserve(dtl_depgraph *g)
{
    size_t cap;
    dtl_dep_node **grown;

    if (g->count < g->cap)
        return 1;
    cap = g->cap ? g->cap * 2u : 16u;
    grown = realloc(g->nodes, cap * sizeof(*grown));
    if (grown == NULL)
        return 0;
    g->nodes = grown;
    g->cap = cap;
    return 1;
}

dtl_dep_node *dtl_depgraph_add(dtl_depgraph *g, uint32_t key)
{
    dtl_dep_node *n = dtl_depgraph_find(g, key);

    if (n != NULL)
        return n;
    if (!dtl_depgraph_reserve(g))
        return NULL;

    n = calloc(1, sizeof(*n));
    if (n == NULL)
        return NULL;
    n->key = key;
    g->nodes[g->count++] = n;
    return n;
}

/* Grow a node's edge array by one slot. */
static int dtl_dep_node_reserve(dtl_dep_node *n)
{
    size_t cap;
    dtl_dep_node **grown;

    if (n->nedges < n->edge_cap)
        return 1;
    cap = n->edge_cap ? n->edge_cap * 2u : 4u;
    grown = realloc(n->edges, cap * sizeof(*grown));
    if (grown == NULL)
        return 0;
    n->edges = grown;
    n->edge_cap = cap;
    return 1;
}

dtl_err dtl_depgraph_edge(dtl_depgraph *g, uint32_t from, uint32_t to)
{
    dtl_dep_node *u = dtl_depgraph_add(g, from);
    dtl_dep_node *v = dtl_depgraph_add(g, to);
    size_t i;

    if (u == NULL || v == NULL)
        return DTL_ERR_OOM;

    /* Coalesce a duplicate edge. */
    for (i = 0; i < u->nedges; i++)
        if (u->edges[i] == v)
            return DTL_OK;

    if (!dtl_dep_node_reserve(u))
        return DTL_ERR_OOM;
    u->edges[u->nedges++] = v;
    return DTL_OK;
}

/* Remove edges pointing at `target` from node n's edge array, in place. */
static void dtl_dep_node_unlink(dtl_dep_node *n, const dtl_dep_node *target)
{
    size_t w = 0;
    size_t i;
    for (i = 0; i < n->nedges; i++) {
        if (n->edges[i] != target)
            n->edges[w++] = n->edges[i];
    }
    n->nedges = w;
}

void dtl_depgraph_remove(dtl_depgraph *g, uint32_t key)
{
    size_t idx = g->count;
    size_t i;
    dtl_dep_node *victim;

    for (i = 0; i < g->count; i++) {
        if (g->nodes[i]->key == key) {
            idx = i;
            break;
        }
    }
    if (idx == g->count)
        return; /* absent */

    victim = g->nodes[idx];

    /* Unlink the victim from the nodes that may reference it. Edges run from an
     * earlier-established source to its target, so only nodes below the victim's
     * table position can hold an edge into it. */
    for (i = 0; i < idx; i++)
        dtl_dep_node_unlink(g->nodes[i], victim);

    /* Free the victim's own edge array and the node, then compact the table. */
    free(victim->edges);
    free(victim);
    for (i = idx; i + 1 < g->count; i++)
        g->nodes[i] = g->nodes[i + 1];
    g->count--;
}

/* DFS post-order, detecting back-edges as cycles. mark: 0=white 1=grey 2=black */
static dtl_err dtl_dep_visit(dtl_dep_node *n, uint32_t *out, size_t out_cap,
                             size_t *out_len)
{
    size_t i;

    if (n->mark == 2)
        return DTL_OK;
    if (n->mark == 1)
        return DTL_ERR_BADRECORD; /* grey node revisited: a cycle */

    n->mark = 1;
    for (i = 0; i < n->nedges; i++) {
        dtl_err rc = dtl_dep_visit(n->edges[i], out, out_cap, out_len);
        if (rc != DTL_OK)
            return rc;
    }
    n->mark = 2;

    if (*out_len >= out_cap)
        return DTL_ERR_RANGE;
    out[(*out_len)++] = n->key;
    return DTL_OK;
}

dtl_err dtl_depgraph_toposort(dtl_depgraph *g, uint32_t *out_keys,
                              size_t out_cap, size_t *out_len)
{
    size_t i;

    if (g == NULL || out_keys == NULL || out_len == NULL)
        return DTL_ERR_INVAL;

    for (i = 0; i < g->count; i++)
        g->nodes[i]->mark = 0;

    *out_len = 0;
    for (i = 0; i < g->count; i++) {
        dtl_err rc = dtl_dep_visit(g->nodes[i], out_keys, out_cap, out_len);
        if (rc != DTL_OK)
            return rc;
    }
    return DTL_OK;
}

void dtl_depgraph_free(dtl_depgraph *g)
{
    size_t i;

    if (g == NULL)
        return;
    for (i = 0; i < g->count; i++) {
        free(g->nodes[i]->edges);
        free(g->nodes[i]);
    }
    free(g->nodes);
    memset(g, 0, sizeof(*g));
}
