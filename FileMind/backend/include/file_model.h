#ifndef FILEMIND_FILE_MODEL_H
#define FILEMIND_FILE_MODEL_H

#include "database.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    FM_CAT_DOCUMENTS   = 1,
    FM_CAT_PDFS        = 2,
    FM_CAT_IMAGES      = 3,
    FM_CAT_VIDEOS      = 4,
    FM_CAT_AUDIO       = 5,
    FM_CAT_SOURCE_CODE = 6,
    FM_CAT_ARCHIVES    = 7,
    FM_CAT_OTHER       = 8
} FmCategoryId;

typedef struct {
    int64_t id;
    char    file_uid[64];
    char    filename[FM_MAX_NAME];
    char    extension[32];
    char    path[FM_MAX_PATH];
    char    parent_dir[FM_MAX_PATH];
    int64_t size_bytes;
    int     category_id;
    char    category_name[64];
    int64_t created_at;
    int64_t modified_at;
    int64_t accessed_at;
    int64_t indexed_at;
    int64_t last_verified_at;
    int64_t access_count;
    bool    is_symlink;
    char    status[16];     /* ACTIVE, MISSING, TRASHED */
    char    sha256_hash[65];
} FmFileRecord;

typedef struct {
    FmFileRecord *items;
    size_t        count;
    size_t        cap;
} FmFileList;

void fm_file_list_init(FmFileList *list);
bool fm_file_list_push(FmFileList *list, const FmFileRecord *rec);
void fm_file_list_free(FmFileList *list);

/* Category helpers */
const char *fm_model_category_name(int category_id);
int         fm_model_category_id(const char *name);

/* Prepared-statement CRUD */
bool fm_model_upsert_file(FmDatabase *db, FmFileRecord *rec, bool *out_inserted, bool *out_updated);
bool fm_model_get_file_by_id(FmDatabase *db, int64_t id, FmFileRecord *out_rec);
bool fm_model_get_file_by_path(FmDatabase *db, const char *path, FmFileRecord *out_rec);
bool fm_model_list_files(FmDatabase *db, const char *status_filter, int category_id,
                         int limit, int offset, FmFileList *out_list, int64_t *out_total);
bool fm_model_update_file_path_and_status(FmDatabase *db, int64_t id,
                                          const char *new_path, const char *new_status);
bool fm_model_update_file_status(FmDatabase *db, int64_t id, const char *new_status);
bool fm_model_touch_verified(FmDatabase *db, int64_t id, int64_t now_ts);
bool fm_model_increment_access(FmDatabase *db, int64_t id);
bool fm_model_delete_file(FmDatabase *db, int64_t id);

/* Hash & Tags CRUD */
bool fm_model_upsert_hash(FmDatabase *db, int64_t file_id, const char *sha256_hex);
bool fm_model_add_tag(FmDatabase *db, int64_t file_id, const char *tag, const char *source);
bool fm_model_get_tags(FmDatabase *db, int64_t file_id, char ***out_tags, size_t *out_count);
void fm_model_free_tags(char **tags, size_t count);

/* JSON serialization */
bool fm_model_file_to_json(const FmFileRecord *rec, FmStrBuf *sb);

#endif /* FILEMIND_FILE_MODEL_H */
