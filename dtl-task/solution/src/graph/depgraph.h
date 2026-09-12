#ifndef DTL_GRAPH_DEPGRAPH_H
#define DTL_GRAPH_DEPGRAPH_H

#include <stddef.h>
#include <stdint.h>

#include "core/err.h"

/*
 * graph/depgraph -- a dependency graph over heap-allocated nodes.
 *
 * The merge/repack tools order records by inter-record dependencies (a record
 * that references another must be emitted after it). That ordering is a small
 * DAG: each node is one record identity, and a directed edge u->v means u
 * depends on v. This module builds the graph, detects cycles, and produces a
 * topological order.
 *
 * Each node owns a heap-allocated array of pointers to the nodes it depends on
 * (its out-edges). Nodes themselves are individually heap-allocated and owned by
 * the graph; adding an edge may grow the source node's edge array. Removing a
 * node unlinks it from every other node's edge array and frees it, so dangling
 * edges never persist -- that is the invariant the removal path maintains.
 *
 * Node identity is a caller-supplied uint32_t key; the graph keeps a flat lookup
 * so an edge can be added by key before both endpoints exist.
 */

typedef struct dtl_dep_node {
    uint32_t              key;      /* caller identity                        */
    struct dtl_dep_node **edges;    /* out-edges: nodes this one depends on   */
    size_t                nedges;
    size_t                edge_cap;
    uint8_t               mark;     /* traversal colour (topo/cycle)          */
    uint8_t               removed;  /* set transiently during removal         */
} dtl_dep_node;

typedef struct dtl_depgraph {
    dtl_dep_node **nodes;   /* all nodes, owned                               */
    size_t         count;
    size_t         cap;
} dtl_depgraph;

/* dtl_depgraph_init -- empty graph. */
void dtl_depgraph_init(dtl_depgraph *g);

/*
 * dtl_depgraph_add -- ensure a node with `key` exists and return it, or NULL on
 * allocation failure. Idempotent: a repeated key returns the existing node.
 */
dtl_dep_node *dtl_depgraph_add(dtl_depgraph *g, uint32_t key);

/*
 * dtl_depgraph_edge -- add an edge from -> to (from depends on to), creating
 * either endpoint if absent. Returns DTL_OK or DTL_ERR_OOM. Duplicate edges are
 * coalesced.
 */
dtl_err dtl_depgraph_edge(dtl_depgraph *g, uint32_t from, uint32_t to);

/*
 * dtl_depgraph_remove -- remove the node with `key`, unlink it from every other
 * node's edge list, and free it. A no-op if the key is absent. After this, no
 * remaining node holds an edge to the removed one.
 */
void dtl_depgraph_remove(dtl_depgraph *g, uint32_t key);

/*
 * dtl_depgraph_toposort -- write a topological order of the node keys into
 * out_keys (capacity out_cap). Sets *out_len to the count. Returns
 * DTL_ERR_RANGE if out_cap is too small, DTL_ERR_BADRECORD if the graph has a
 * cycle, else DTL_OK.
 */
dtl_err dtl_depgraph_toposort(dtl_depgraph *g, uint32_t *out_keys,
                              size_t out_cap, size_t *out_len);

/* dtl_depgraph_free -- free every node (and its edge array) and the node table. */
void dtl_depgraph_free(dtl_depgraph *g);

#endif /* DTL_GRAPH_DEPGRAPH_H */
