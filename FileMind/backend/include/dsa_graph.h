#ifndef FILEMIND_DSA_GRAPH_H
#define FILEMIND_DSA_GRAPH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct FmGraphEdge {
    int64_t             target_id;
    double              weight;
    char                relation_type[32];
    char                reason[128];
    struct FmGraphEdge *next;
} FmGraphEdge;

typedef struct {
    int64_t      node_id;
    FmGraphEdge *edges;
} FmGraphNode;

typedef struct {
    FmGraphNode *nodes;
    size_t       node_count;
    size_t       node_cap;
} FmGraph;

typedef struct {
    int64_t node_id;
    int     depth;
    double  edge_weight;
    char    relation_type[32];
    char    reason[128];
} FmGraphVisitResult;

typedef void (*FmGraphVisitCb)(const FmGraphVisitResult *res, void *ctx);

void fm_graph_init(FmGraph *g);
bool fm_graph_add_node(FmGraph *g, int64_t node_id);
bool fm_graph_add_edge(FmGraph *g, int64_t src_id, int64_t dst_id,
                       double weight, const char *relation_type, const char *reason,
                       bool undirected);
bool fm_graph_has_node(const FmGraph *g, int64_t node_id);
void fm_graph_bfs(const FmGraph *g, int64_t start_id, int max_depth,
                  FmGraphVisitCb cb, void *ctx);
void fm_graph_dfs(const FmGraph *g, int64_t start_id, int max_depth,
                  FmGraphVisitCb cb, void *ctx);
void fm_graph_destroy(FmGraph *g);

#endif /* FILEMIND_DSA_GRAPH_H */
