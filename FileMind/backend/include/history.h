#ifndef FILEMIND_HISTORY_H
#define FILEMIND_HISTORY_H

#include "database.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int64_t id;
    int64_t file_id;
    char    event_type[32];
    char    old_path[FM_MAX_PATH];
    char    new_path[FM_MAX_PATH];
    char    old_filename[FM_MAX_NAME];
    char    new_filename[FM_MAX_NAME];
    int64_t size_bytes;
    int64_t modified_at;
    char    sha256_hash[65];
    bool    is_metadata_only;
    char    note[256];
    int64_t recorded_at;
} FmHistoryEntry;

typedef struct {
    FmHistoryEntry *items;
    size_t          count;
    size_t          cap;
} FmHistoryList;

void fm_history_list_init(FmHistoryList *list);
void fm_history_list_free(FmHistoryList *list);

bool fm_history_record(FmDatabase *db, int64_t file_id, const char *event_type,
                       const char *old_path, const char *new_path,
                       int64_t size_bytes, int64_t modified_at,
                       const char *sha256_hash, const char *note);

bool fm_history_get_all(FmDatabase *db, int limit, int offset, FmHistoryList *out_list);
bool fm_history_get_for_file(FmDatabase *db, int64_t file_id, int limit, FmHistoryList *out_list);
bool fm_history_list_to_json(const FmHistoryList *list, FmStrBuf *sb);

#endif /* FILEMIND_HISTORY_H */
