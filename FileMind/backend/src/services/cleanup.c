#include "cleanup.h"
#include "hashing.h"
#include "json_utils.h"
#include "platform.h"
#include "recycle_bin.h"
#include "storage.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void fm_cleanup_plan_free(FmCleanupPlan *plan) {
    if (!plan) return;
    fm_free((void **)&plan->items);
    plan->item_count = 0;
}

static bool plan_has_file(const FmCleanupPlan *plan, int64_t fid) {
    for (size_t i = 0; i < plan->item_count; i++) {
        if (plan->items[i].file_id == fid) return true;
    }
    return false;
}

static void add_cleanup_item(FmCleanupPlan *plan, size_t *cap, const FmFileRecord *f,
                             const char *reason, const char *action) {
    if (plan_has_file(plan, f->id)) return;
    if (plan->item_count == *cap) {
        *cap = (*cap == 0) ? 16 : (*cap * 2);
        FmCleanupItem *ni = (FmCleanupItem *)fm_realloc(plan->items, (*cap) * sizeof(FmCleanupItem));
        if (!ni) return;
        plan->items = ni;
    }
    FmCleanupItem *it = &plan->items[plan->item_count++];
    memset(it, 0, sizeof(*it));
    it->file_id = f->id;
    fm_strlcpy(it->filename, f->filename, sizeof(it->filename));
    fm_strlcpy(it->file_path, f->path, sizeof(it->file_path));
    it->size_bytes = f->size_bytes;
    fm_strlcpy(it->reason, reason, sizeof(it->reason));
    fm_strlcpy(it->recommended_action, action, sizeof(it->recommended_action));
    plan->potential_savings_bytes += f->size_bytes;
}

bool fm_cleanup_preview(FmDatabase *db, int64_t large_threshold_bytes,
                        FmCleanupPlan *out_plan, char *err_buf, size_t err_size) {
    if (!db || !db->conn || !out_plan) return false;
    (void)err_buf; (void)err_size;
    memset(out_plan, 0, sizeof(*out_plan));

    if (large_threshold_bytes <= 0) {
        large_threshold_bytes = 10LL * 1024LL * 1024LL; /* 10 MB default */
    }

    fm_generate_uid("cln", out_plan->plan_uid, sizeof(out_plan->plan_uid));
    fm_strlcpy(out_plan->status, "PENDING", sizeof(out_plan->status));

    size_t cap = 16;
    out_plan->items = (FmCleanupItem *)fm_calloc(cap, sizeof(FmCleanupItem));
    if (!out_plan->items) return false;

    /* 1. Exact duplicate files (keep index 0 as original; recommend MOVE_TO_BIN for copies) */
    FmDuplicateReport dups;
    if (fm_duplicates_find(db, &dups)) {
        for (size_t g = 0; g < dups.group_count; g++) {
            const FmDuplicateGroup *grp = &dups.groups[g];
            for (size_t j = 1; j < grp->files.count; j++) {
                char reason[128];
                snprintf(reason, sizeof(reason), "Exact duplicate of %s", grp->files.items[0].filename);
                add_cleanup_item(out_plan, &cap, &grp->files.items[j], reason, "MOVE_TO_BIN");
            }
        }
        fm_duplicates_free(&dups);
    }

    /* 2. Large files above threshold (marked REVIEW_LARGE, not auto-trashed) */
    FmFileList largest;
    fm_file_list_init(&largest);
    if (fm_storage_get_largest(db, 20, &largest)) {
        for (size_t i = 0; i < largest.count; i++) {
            if (largest.items[i].size_bytes >= large_threshold_bytes) {
                add_cleanup_item(out_plan, &cap, &largest.items[i],
                                 "Large file exceeding threshold", "REVIEW_LARGE");
            }
        }
        fm_file_list_free(&largest);
    }

    /* Persist preview */
    fm_db_begin(db);
    const char *psql =
        "INSERT INTO cleanup_plans (plan_uid, potential_savings, status, created_at) "
        "VALUES (?, ?, 'PENDING', ?);";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, psql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, out_plan->plan_uid, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 2, out_plan->potential_savings_bytes);
        sqlite3_bind_int64(stmt, 3, fm_platform_now_sec());
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            out_plan->plan_id = sqlite3_last_insert_rowid(db->conn);
        }
        sqlite3_finalize(stmt);
    }

    if (out_plan->plan_id > 0) {
        const char *isql =
            "INSERT INTO cleanup_plan_items (plan_id, file_id, file_path, size_bytes, reason, recommended_act, executed) "
            "VALUES (?, ?, ?, ?, ?, ?, 0);";
        for (size_t i = 0; i < out_plan->item_count; i++) {
            sqlite3_stmt *istmt = NULL;
            if (sqlite3_prepare_v2(db->conn, isql, -1, &istmt, NULL) == SQLITE_OK) {
                sqlite3_bind_int64(istmt, 1, out_plan->plan_id);
                sqlite3_bind_int64(istmt, 2, out_plan->items[i].file_id);
                sqlite3_bind_text(istmt, 3, out_plan->items[i].file_path, -1, SQLITE_TRANSIENT);
                sqlite3_bind_int64(istmt, 4, out_plan->items[i].size_bytes);
                sqlite3_bind_text(istmt, 5, out_plan->items[i].reason, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(istmt, 6, out_plan->items[i].recommended_action, -1, SQLITE_TRANSIENT);
                sqlite3_step(istmt);
                sqlite3_finalize(istmt);
            }
        }
    }
    fm_db_commit(db);
    return true;
}

bool fm_cleanup_execute(FmDatabase *db, FmOpManager *ops, const char *plan_uid,
                        bool approved, int64_t *out_trashed_count,
                        int64_t *out_freed_bytes, char *err_buf, size_t err_size) {
    if (!db || !db->conn || !plan_uid) return false;
    if (out_trashed_count) *out_trashed_count = 0;
    if (out_freed_bytes) *out_freed_bytes = 0;

    if (!approved) {
        if (err_buf) snprintf(err_buf, err_size, "Explicit user approval (approved=true) is required to execute cleanup");
        return false;
    }

    int64_t plan_id = 0;
    char status[16] = {0};
    sqlite3_stmt *pstmt = NULL;
    if (sqlite3_prepare_v2(db->conn, "SELECT id, status FROM cleanup_plans WHERE plan_uid = ?;",
                           -1, &pstmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_text(pstmt, 1, plan_uid, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(pstmt) == SQLITE_ROW) {
        plan_id = sqlite3_column_int64(pstmt, 0);
        fm_strlcpy(status, (const char *)sqlite3_column_text(pstmt, 1), sizeof(status));
    }
    sqlite3_finalize(pstmt);

    if (plan_id <= 0) {
        if (err_buf) snprintf(err_buf, err_size, "Cleanup plan not found: %s", plan_uid);
        return false;
    }
    if (strcmp(status, "PENDING") != 0) {
        if (err_buf) snprintf(err_buf, err_size, "Cleanup plan already %s", status);
        return false;
    }

    const char *isql =
        "SELECT id, file_id, size_bytes, reason FROM cleanup_plan_items "
        "WHERE plan_id = ? AND recommended_act = 'MOVE_TO_BIN' AND executed = 0;";
    sqlite3_stmt *istmt = NULL;
    if (sqlite3_prepare_v2(db->conn, isql, -1, &istmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(istmt, 1, plan_id);

    typedef struct { int64_t item_id; int64_t file_id; int64_t size; char reason[128]; } ClnRow;
    size_t cap = 16, cnt = 0;
    ClnRow *rows = (ClnRow *)fm_calloc(cap, sizeof(ClnRow));
    if (!rows) { sqlite3_finalize(istmt); return false; }

    while (sqlite3_step(istmt) == SQLITE_ROW) {
        if (cnt == cap) {
            cap *= 2;
            ClnRow *nr = (ClnRow *)fm_realloc(rows, cap * sizeof(ClnRow));
            if (!nr) break;
            rows = nr;
        }
        rows[cnt].item_id = sqlite3_column_int64(istmt, 0);
        rows[cnt].file_id = sqlite3_column_int64(istmt, 1);
        rows[cnt].size    = sqlite3_column_int64(istmt, 2);
        fm_strlcpy(rows[cnt].reason, (const char *)sqlite3_column_text(istmt, 3), 128);
        cnt++;
    }
    sqlite3_finalize(istmt);

    int64_t trashed = 0, freed = 0;
    for (size_t i = 0; i < cnt; i++) {
        int64_t bin_id = 0;
        char berr[FM_MAX_ERR] = {0};
        if (fm_recycle_move_to_bin(db, ops, rows[i].file_id, rows[i].reason, &bin_id, berr, sizeof(berr))) {
            trashed++;
            freed += rows[i].size;
            sqlite3_stmt *ustmt = NULL;
            if (sqlite3_prepare_v2(db->conn, "UPDATE cleanup_plan_items SET executed = 1 WHERE id = ?;",
                                   -1, &ustmt, NULL) == SQLITE_OK) {
                sqlite3_bind_int64(ustmt, 1, rows[i].item_id);
                sqlite3_step(ustmt);
                sqlite3_finalize(ustmt);
            }
        }
    }
    fm_free((void **)&rows);

    sqlite3_stmt *upstmt = NULL;
    if (sqlite3_prepare_v2(db->conn,
            "UPDATE cleanup_plans SET status = 'EXECUTED', executed_at = ? WHERE id = ?;",
            -1, &upstmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(upstmt, 1, fm_platform_now_sec());
        sqlite3_bind_int64(upstmt, 2, plan_id);
        sqlite3_step(upstmt);
        sqlite3_finalize(upstmt);
    }

    if (out_trashed_count) *out_trashed_count = trashed;
    if (out_freed_bytes) *out_freed_bytes = freed;
    return true;
}

bool fm_cleanup_plan_to_json(const FmCleanupPlan *plan, FmStrBuf *sb) {
    if (!plan || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "plan_id", plan->plan_id, true);
    fm_json_kv_str(sb, "plan_uid", plan->plan_uid, true);
    fm_json_kv_i64(sb, "potential_savings_bytes", plan->potential_savings_bytes, true);
    fm_json_kv_str(sb, "status", plan->status, true);
    fm_json_kv_bool(sb, "requires_approval", true, true);
    fm_json_kv_i64(sb, "total_items", (int64_t)plan->item_count, true);
    fm_strbuf_append(sb, "\"items\":[");
    for (size_t i = 0; i < plan->item_count; i++) {
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_strbuf_append_char(sb, '{');
        fm_json_kv_i64(sb, "file_id", plan->items[i].file_id, true);
        fm_json_kv_str(sb, "filename", plan->items[i].filename, true);
        fm_json_kv_str(sb, "file_path", plan->items[i].file_path, true);
        fm_json_kv_i64(sb, "size_bytes", plan->items[i].size_bytes, true);
        fm_json_kv_str(sb, "reason", plan->items[i].reason, true);
        fm_json_kv_str(sb, "recommended_action", plan->items[i].recommended_action, false);
        fm_strbuf_append_char(sb, '}');
    }
    fm_strbuf_append(sb, "]}");
    return true;
}
