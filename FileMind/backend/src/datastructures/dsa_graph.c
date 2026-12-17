#include "dsa_graph.h"
#include "dsa_queue.h"
#include "dsa_stack.h"
#include "utils.h"
#include <stdlib.h>
#include <string.h>

static int find_node_index(const FmGraph *g, int64_t node_id) {
    if (!g) return -1;
    for (size_t i = 0; i < g->node_count; i++) {
        if (g->nodes[i].node_id == node_id) return (int)i;
    }
    return -1;
}

void fm_graph_init(FmGraph *g) {
    if (!g) return;
    g->nodes = NULL;
    g->node_count = 0;
    g->node_cap = 0;
}

bool fm_graph_add_node(FmGraph *g, int64_t node_id) {
    if (!g) return false;
    if (find_node_index(g, node_id) >= 0) return true;
    if (g->node_count == g->node_cap) {
        size_t ncap = g->node_cap == 0 ? 16 : g->node_cap * 2;
        FmGraphNode *nn = (FmGraphNode *)fm_realloc(g->nodes, ncap * sizeof(FmGraphNode));
        if (!nn) return false;
        g->nodes = nn;
        g->node_cap = ncap;
    }
    g->nodes[g->node_count].node_id = node_id;
    g->nodes[g->node_count].edges = NULL;
    g->node_count++;
    return true;
}

static bool add_directed_edge(FmGraph *g, int64_t src_id, int64_t dst_id,
                              double weight, const char *relation_type, const char *reason) {
    if (!fm_graph_add_node(g, src_id) || !fm_graph_add_node(g, dst_id)) return false;
    int sidx = find_node_index(g, src_id);
    if (sidx < 0) return false;

    for (FmGraphEdge *e = g->nodes[sidx].edges; e; e = e->next) {
        if (e->target_id == dst_id &&
            fm_strcasecmp(e->relation_type, relation_type ? relation_type : "") == 0) {
            if (weight > e->weight) e->weight = weight;
            return true;
        }
    }

    FmGraphEdge *edge = (FmGraphEdge *)fm_calloc(1, sizeof(FmGraphEdge));
    if (!edge) return false;
    edge->target_id = dst_id;
    edge->weight = weight;
    fm_strlcpy(edge->relation_type, relation_type ? relation_type : "RELATED", sizeof(edge->relation_type));
    fm_strlcpy(edge->reason, reason ? reason : "", sizeof(edge->reason));
    edge->next = g->nodes[sidx].edges;
    g->nodes[sidx].edges = edge;
    return true;
}

bool fm_graph_add_edge(FmGraph *g, int64_t src_id, int64_t dst_id,
                       double weight, const char *relation_type, const char *reason,
                       bool undirected) {
    if (!g || src_id == dst_id) return false;
    bool ok = add_directed_edge(g, src_id, dst_id, weight, relation_type, reason);
    if (ok && undirected) {
        ok = add_directed_edge(g, dst_id, src_id, weight, relation_type, reason);
    }
    return ok;
}

bool fm_graph_has_node(const FmGraph *g, int64_t node_id) {
    return find_node_index(g, node_id) >= 0;
}

typedef struct {
    int    node_idx;
    int    depth;
    double weight;
    char   relation_type[32];
    char   reason[128];
} GraphStep;

void fm_graph_bfs(const FmGraph *g, int64_t start_id, int max_depth,
                  FmGraphVisitCb cb, void *ctx) {
    if (!g || !cb || g->node_count == 0) return;
    int start_idx = find_node_index(g, start_id);
    if (start_idx < 0) return;
    if (max_depth <= 0) max_depth = 2;

    bool *visited = (bool *)fm_calloc(g->node_count, sizeof(bool));
    if (!visited) return;

    FmQueue q;
    fm_queue_init(&q);

    visited[start_idx] = true;
    GraphStep *init = (GraphStep *)fm_calloc(1, sizeof(GraphStep));
    if (!init) { fm_free((void **)&visited); return; }
    init->node_idx = start_idx;
    init->depth = 0;
    fm_queue_enqueue(&q, init);

    while (!fm_queue_is_empty(&q)) {
        GraphStep *cur = (GraphStep *)fm_queue_dequeue(&q);
        if (cur->depth > 0) {
            FmGraphVisitResult res;
            res.node_id = g->nodes[cur->node_idx].node_id;
            res.depth = cur->depth;
            res.edge_weight = cur->weight;
            fm_strlcpy(res.relation_type, cur->relation_type, sizeof(res.relation_type));
            fm_strlcpy(res.reason, cur->reason, sizeof(res.reason));
            cb(&res, ctx);
        }

        if (cur->depth < max_depth) {
            for (FmGraphEdge *e = g->nodes[cur->node_idx].edges; e; e = e->next) {
                int nidx = find_node_index(g, e->target_id);
                if (nidx >= 0 && !visited[nidx]) {
                    visited[nidx] = true;
                    GraphStep *nxt = (GraphStep *)fm_calloc(1, sizeof(GraphStep));
                    if (!nxt) continue;
                    nxt->node_idx = nidx;
                    nxt->depth = cur->depth + 1;
                    nxt->weight = e->weight;
                    fm_strlcpy(nxt->relation_type, e->relation_type, sizeof(nxt->relation_type));
                    fm_strlcpy(nxt->reason, e->reason, sizeof(nxt->reason));
                    fm_queue_enqueue(&q, nxt);
                }
            }
        }
        fm_free((void **)&cur);
    }

    fm_queue_destroy(&q, free);
    fm_free((void **)&visited);
}

void fm_graph_dfs(const FmGraph *g, int64_t start_id, int max_depth,
                  FmGraphVisitCb cb, void *ctx) {
    if (!g || !cb || g->node_count == 0) return;
    int start_idx = find_node_index(g, start_id);
    if (start_idx < 0) return;
    if (max_depth <= 0) max_depth = 3;

    bool *visited = (bool *)fm_calloc(g->node_count, sizeof(bool));
    if (!visited) return;

    FmStack st;
    fm_stack_init(&st);

    GraphStep *init = (GraphStep *)fm_calloc(1, sizeof(GraphStep));
    if (!init) { fm_free((void **)&visited); return; }
    init->node_idx = start_idx;
    init->depth = 0;
    fm_stack_push(&st, init);

    while (!fm_stack_is_empty(&st)) {
        GraphStep *cur = (GraphStep *)fm_stack_pop(&st);
        if (visited[cur->node_idx]) {
            fm_free((void **)&cur);
            continue;
        }
        visited[cur->node_idx] = true;

        if (cur->depth > 0) {
            FmGraphVisitResult res;
            res.node_id = g->nodes[cur->node_idx].node_id;
            res.depth = cur->depth;
            res.edge_weight = cur->weight;
            fm_strlcpy(res.relation_type, cur->relation_type, sizeof(res.relation_type));
            fm_strlcpy(res.reason, cur->reason, sizeof(res.reason));
            cb(&res, ctx);
        }

        if (cur->depth < max_depth) {
            for (FmGraphEdge *e = g->nodes[cur->node_idx].edges; e; e = e->next) {
                int nidx = find_node_index(g, e->target_id);
                if (nidx >= 0 && !visited[nidx]) {
                    GraphStep *nxt = (GraphStep *)fm_calloc(1, sizeof(GraphStep));
                    if (!nxt) continue;
                    nxt->node_idx = nidx;
                    nxt->depth = cur->depth + 1;
                    nxt->weight = e->weight;
                    fm_strlcpy(nxt->relation_type, e->relation_type, sizeof(nxt->relation_type));
                    fm_strlcpy(nxt->reason, e->reason, sizeof(nxt->reason));
                    fm_stack_push(&st, nxt);
                }
            }
        }
        fm_free((void **)&cur);
    }

    fm_stack_destroy(&st, free);
    fm_free((void **)&visited);
}

void fm_graph_destroy(FmGraph *g) {
    if (!g) return;
    for (size_t i = 0; i < g->node_count; i++) {
        FmGraphEdge *e = g->nodes[i].edges;
        while (e) {
            FmGraphEdge *nxt = e->next;
            fm_free((void **)&e);
            e = nxt;
        }
    }
    fm_free((void **)&g->nodes);
    g->node_count = 0;
    g->node_cap = 0;
}
