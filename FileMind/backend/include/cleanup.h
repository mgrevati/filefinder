#ifndef FILEMIND_CLEANUP_H
#define FILEMIND_CLEANUP_H

#include "database.h"
#include "operations.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int64_t file_id;
    char    filename[FM_MAX_NAME];
    char    file_path[FM_MAX_PATH];
    int64_t size_bytes;
    char    reason[128];
    char    recommended_action[32]; /* MOVE_TO_BIN or REVIEW_LARGE */
    bool    executed;
} FmCleanupItem;

typedef struct {
    int64_t        plan_id;
    char           plan_uid[64];
    int64_t        potential_savings_bytes;
    char           status[16];
    FmCleanupItem *items;
    size_t         item_count;
} FmCleanupPlan;

void fm_cleanup_plan_free(FmCleanupPlan *plan);

/* Simulate storage cleanup: identifies duplicates & large files without deleting */
bool fm_cleanup_preview(FmDatabase *db, int64_t large_threshold_bytes,
                        FmCleanupPlan *out_plan, char *err_buf, size_t err_size);

/* Execute approved cleanup plan (moves duplicate items to Smart Recycle Bin) */
bool fm_cleanup_execute(FmDatabase *db, FmOpManager *ops, const char *plan_uid,
                        bool approved, int64_t *out_trashed_count,
                        int64_t *out_freed_bytes, char *err_buf, size_t err_size);

bool fm_cleanup_plan_to_json(const FmCleanupPlan *plan, FmStrBuf *sb);

#endif /* FILEMIND_CLEANUP_H */
