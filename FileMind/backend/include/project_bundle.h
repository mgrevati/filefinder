#ifndef FILEMIND_PROJECT_BUNDLE_H
#define FILEMIND_PROJECT_BUNDLE_H

#include "database.h"
#include "file_model.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int64_t    id;
    char       name[128];
    char       description[256];
    char       topic_keywords[256];
    bool       is_auto;
    int64_t    created_at;
    int64_t    updated_at;
    int64_t    file_count;
    FmFileList files;
} FmProjectBundle;

typedef struct {
    FmProjectBundle *items;
    size_t           count;
    size_t           cap;
} FmProjectBundleList;

void fm_bundle_init(FmProjectBundle *b);
void fm_bundle_free(FmProjectBundle *b);
void fm_bundle_list_init(FmProjectBundleList *list);
void fm_bundle_list_free(FmProjectBundleList *list);

bool fm_bundle_create(FmDatabase *db, const char *name, const char *description,
                      const char *topic_keywords, const int64_t *file_ids, size_t file_count,
                      int64_t *out_bundle_id);
bool fm_bundle_add_file(FmDatabase *db, int64_t bundle_id, int64_t file_id);
bool fm_bundle_remove_file(FmDatabase *db, int64_t bundle_id, int64_t file_id);
bool fm_bundle_get(FmDatabase *db, int64_t bundle_id, FmProjectBundle *out_bundle);
bool fm_bundle_list(FmDatabase *db, FmProjectBundleList *out_list);

/* Auto-generate virtual project bundles from shared tags/topics/directories (no disk moves) */
int64_t fm_bundle_auto_generate(FmDatabase *db);

bool fm_bundle_to_json(const FmProjectBundle *b, bool include_files, FmStrBuf *sb);
bool fm_bundle_list_to_json(const FmProjectBundleList *list, FmStrBuf *sb);

#endif /* FILEMIND_PROJECT_BUNDLE_H */
