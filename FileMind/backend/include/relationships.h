#ifndef FILEMIND_RELATIONSHIPS_H
#define FILEMIND_RELATIONSHIPS_H

#include "database.h"
#include "dsa_graph.h"
#include "file_model.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    FmFileRecord file;
    int          hop_distance;
    double       weight;
    char         relation_type[32];
    char         reason[128];
} FmRelatedFileHit;

typedef struct {
    FmRelatedFileHit *items;
    size_t            count;
    size_t            cap;
} FmRelatedFileList;

void fm_related_list_init(FmRelatedFileList *list);
void fm_related_list_free(FmRelatedFileList *list);

/* Compute file relationships from tags, categories, bundles & content and persist in SQLite */
int64_t fm_relationships_rebuild(FmDatabase *db);

/* Build Graph and traverse related files via BFS (default) or DFS */
bool fm_relationships_discover(FmDatabase *db, int64_t file_id, int max_depth,
                               bool use_dfs, FmRelatedFileList *out_list);
bool fm_related_list_to_json(const FmRelatedFileList *list, const char *traversal, FmStrBuf *sb);

#endif /* FILEMIND_RELATIONSHIPS_H */
