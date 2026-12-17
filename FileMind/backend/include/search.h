#ifndef FILEMIND_SEARCH_H
#define FILEMIND_SEARCH_H

#include "database.h"
#include "datastructures.h"
#include "file_model.h"
#include "utils.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    FmTrie      filename_trie;
    FmHashTable path_table;
    FmAVLTree   id_tree;
    FmDynArray  sorted_by_size;
    bool        initialized;
} FmSearchIndex;

typedef struct {
    char    filename[FM_MAX_NAME];
    char    extension[32];
    char    keyword[128];
    char    category[64];
    int64_t min_size;       /* -1 = unset */
    int64_t max_size;       /* -1 = unset */
    int64_t modified_after; /*  0 = unset */
    int64_t modified_before;/*  0 = unset */
    int     limit;
    int     offset;
} FmSearchFilter;

/* In-memory DSA index lifecycle */
bool fm_search_index_init(FmSearchIndex *idx);
bool fm_search_index_rebuild(FmSearchIndex *idx, FmDatabase *db);
void fm_search_index_destroy(FmSearchIndex *idx);

/* Fast Trie autocomplete & HashTable/AVL lookup */
size_t fm_search_suggest(const FmSearchIndex *idx, const char *prefix,
                         char **out_names, int64_t *out_ids, size_t max_results);
const FmFileRecord *fm_search_lookup_by_path(const FmSearchIndex *idx, const char *path);
const FmFileRecord *fm_search_lookup_by_id(const FmSearchIndex *idx, int64_t file_id);

/* Combined filter search backed by SQLite prepared statements */
bool fm_search_query(FmDatabase *db, const FmSearchFilter *filter,
                     FmFileList *out_results, int64_t *out_total);

#endif /* FILEMIND_SEARCH_H */
