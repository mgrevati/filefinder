#ifndef FILEMIND_RECYCLE_BIN_H
#define FILEMIND_RECYCLE_BIN_H

#include "database.h"
#include "operations.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int64_t id;
    int64_t file_id;
    char    filename[FM_MAX_NAME];
    char    original_path[FM_MAX_PATH];
    char    trash_path[FM_MAX_PATH];
    int64_t size_bytes;
    char    reason[128];
    int64_t deleted_at;
    bool    restored;
} FmRecycleItem;

typedef struct {
    FmRecycleItem *items;
    size_t         count;
    size_t         cap;
} FmRecycleList;

void fm_recycle_list_init(FmRecycleList *list);
void fm_recycle_list_free(FmRecycleList *list);

/* Move file into controlled recycle bin (non-destructive) */
bool fm_recycle_move_to_bin(FmDatabase *db, FmOpManager *ops, int64_t file_id,
                            const char *reason, int64_t *out_bin_id,
                            char *err_buf, size_t err_size);

/* List active items in recycle bin */
bool fm_recycle_list(FmDatabase *db, FmRecycleList *out_list);

/* Restore file to original location with conflict detection */
bool fm_recycle_restore(FmDatabase *db, FmOpManager *ops, int64_t bin_id,
                        bool rename_on_conflict, bool *out_conflict,
                        char *out_restored_path, size_t out_size,
                        char *err_buf, size_t err_size);

/* Permanently delete from recycle bin ONLY with explicit confirmed == true */
bool fm_recycle_purge(FmDatabase *db, int64_t bin_id, bool confirmed,
                      char *err_buf, size_t err_size);

bool fm_recycle_list_to_json(const FmRecycleList *list, FmStrBuf *sb);

#endif /* FILEMIND_RECYCLE_BIN_H */
