#include "organiser.h"
#include "file_model.h"
#include "history.h"
#include "json_utils.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void fm_organise_plan_free(FmOrganisePlan *plan) {
    if (!plan) return;
    fm_free((void **)&plan->items);
    plan->item_count = 0;
}

static bool dest_used_in_plan(const FmOrganiseItem *items, size_t count, const char *path) {
    for (size_t i = 0; i < count; i++) {
        if (fm_strcasecmp(items[i].destination_path, path) == 0) return true;
    }
    return false;
}

bool fm_organiser_preview(FmDatabase *db, const char *target_root,
                          const char *strategy, FmOrganisePlan *out_plan,
                          char *err_buf, size_t err_size) {
    if (!db || !db->conn || !target_root || !out_plan) return false;
    memset(out_plan, 0, sizeof(*out_plan));

    if (fm_has_path_traversal(target_root)) {
        if (err_buf) snprintf(err_buf, err_size, "Path traversal rejected");
        return false;
    }

    char canonical_root[FM_MAX_PATH];
    if (!fm_platform_canonicalize_path(target_root, canonical_root, sizeof(canonical_root)) ||
        !fm_db_is_path_approved(db, canonical_root)) {
        if (err_buf) snprintf(err_buf, err_size, "Target root is not in approved directories");
        return false;
    }

    const char *strat = (strategy && strategy[0]) ? strategy : "CATEGORY_DATE";
    fm_generate_uid("org", out_plan->plan_uid, sizeof(out_plan->plan_uid));
    fm_strlcpy(out_plan->target_root, canonical_root, sizeof(out_plan->target_root));
    fm_strlcpy(out_plan->strategy, strat, sizeof(out_plan->strategy));
    fm_strlcpy(out_plan->status, "PENDING", sizeof(out_plan->status));

    FmFileList all;
    fm_file_list_init(&all);
    if (!fm_model_list_files(db, "ACTIVE", 0, 10000, 0, &all, NULL)) {
        fm_file_list_free(&all);
        return false;
    }

    size_t cap = 16;
    out_plan->items = (FmOrganiseItem *)fm_calloc(cap, sizeof(FmOrganiseItem));
    if (!out_plan->items) {
        fm_file_list_free(&all);
        return false;
    }

    for (size_t i = 0; i < all.count; i++) {
        const FmFileRecord *f = &all.items[i];
        if (!fm_is_subpath(canonical_root, f->path)) continue;

        char sub1[FM_MAX_PATH], sub2[FM_MAX_PATH], dst_dir[FM_MAX_PATH], dst_path[FM_MAX_PATH];
        fm_join_path(canonical_root, f->category_name[0] ? f->category_name : "Other Files",
                     sub1, sizeof(sub1));

        if (fm_strcasecmp(strat, "CATEGORY_EXT") == 0) {
            const char *ext_folder = f->extension[0] ? f->extension : "no_ext";
            fm_join_path(sub1, ext_folder, dst_dir, sizeof(dst_dir));
        } else {
            char ym[16];
            fm_platform_format_ym(f->modified_at > 0 ? f->modified_at : f->indexed_at, ym, sizeof(ym));
            fm_join_path(sub1, ym, dst_dir, sizeof(dst_dir));
        }
        (void)sub2;

        fm_join_path(dst_dir, f->filename, dst_path, sizeof(dst_path));
        if (fm_strcasecmp(f->path, dst_path) == 0) continue; /* Already organised */

        /* Collision avoidance in preview */
        int suffix = 1;
        while (dest_used_in_plan(out_plan->items, out_plan->item_count, dst_path) ||
               fm_platform_file_exists(dst_path)) {
            char alt_name[FM_MAX_NAME];
            if (f->extension[0]) {
                size_t stem_len = strlen(f->filename) - strlen(f->extension) - 1;
                snprintf(alt_name, sizeof(alt_name), "%.*s_%d.%s",
                         (int)stem_len, f->filename, suffix++, f->extension);
            } else {
                snprintf(alt_name, sizeof(alt_name), "%s_%d", f->filename, suffix++);
            }
            fm_join_path(dst_dir, alt_name, dst_path, sizeof(dst_path));
        }

        if (out_plan->item_count == cap) {
            cap *= 2;
            FmOrganiseItem *ni = (FmOrganiseItem *)fm_realloc(out_plan->items, cap * sizeof(FmOrganiseItem));
            if (!ni) break;
            out_plan->items = ni;
        }
        FmOrganiseItem *it = &out_plan->items[out_plan->item_count++];
        memset(it, 0, sizeof(*it));
        it->file_id = f->id;
        fm_strlcpy(it->filename, f->filename, sizeof(it->filename));
        fm_strlcpy(it->source_path, f->path, sizeof(it->source_path));
        fm_strlcpy(it->destination_path, dst_path, sizeof(it->destination_path));
        fm_strlcpy(it->category_name, f->category_name, sizeof(it->category_name));
    }
    fm_file_list_free(&all);

    /* Persist preview in SQLite */
    fm_db_begin(db);
    const char *psql =
        "INSERT INTO organise_plans (plan_uid, target_root, strategy, status, created_at) "
        "VALUES (?, ?, ?, 'PENDING', ?);";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, psql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, out_plan->plan_uid, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, out_plan->target_root, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, out_plan->strategy, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 4, fm_platform_now_sec());
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            out_plan->plan_id = sqlite3_last_insert_rowid(db->conn);
        }
        sqlite3_finalize(stmt);
    }

    if (out_plan->plan_id > 0) {
        const char *isql =
            "INSERT INTO organise_plan_items (plan_id, file_id, source_path, destination_path, category_name, executed) "
            "VALUES (?, ?, ?, ?, ?, 0);";
        for (size_t i = 0; i < out_plan->item_count; i++) {
            sqlite3_stmt *istmt = NULL;
            if (sqlite3_prepare_v2(db->conn, isql, -1, &istmt, NULL) == SQLITE_OK) {
                sqlite3_bind_int64(istmt, 1, out_plan->plan_id);
                sqlite3_bind_int64(istmt, 2, out_plan->items[i].file_id);
                sqlite3_bind_text(istmt, 3, out_plan->items[i].source_path, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(istmt, 4, out_plan->items[i].destination_path, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(istmt, 5, out_plan->items[i].category_name, -1, SQLITE_TRANSIENT);
                sqlite3_step(istmt);
                sqlite3_finalize(istmt);
            }
        }
    }
    fm_db_commit(db);
    return true;
}

bool fm_organiser_execute(FmDatabase *db, FmOpManager *ops, const char *plan_uid,
                          bool approved, int64_t *out_moved_count,
                          char *err_buf, size_t err_size) {
    if (!db || !db->conn || !plan_uid) return false;
    if (out_moved_count) *out_moved_count = 0;

    if (!approved) {
        if (err_buf) snprintf(err_buf, err_size, "Explicit user approval (approved=true) is required to execute organisation");
        return false;
    }

    int64_t plan_id = 0;
    char status[16] = {0};
    const char *psql = "SELECT id, status FROM organise_plans WHERE plan_uid = ?;";
    sqlite3_stmt *pstmt = NULL;
    if (sqlite3_prepare_v2(db->conn, psql, -1, &pstmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_text(pstmt, 1, plan_uid, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(pstmt) == SQLITE_ROW) {
        plan_id = sqlite3_column_int64(pstmt, 0);
        fm_strlcpy(status, (const char *)sqlite3_column_text(pstmt, 1), sizeof(status));
    }
    sqlite3_finalize(pstmt);

    if (plan_id <= 0) {
        if (err_buf) snprintf(err_buf, err_size, "Organisation plan not found: %s", plan_uid);
        return false;
    }
    if (strcmp(status, "PENDING") != 0) {
        if (err_buf) snprintf(err_buf, err_size, "Organisation plan is already %s", status);
        return false;
    }

    const char *isql =
        "SELECT id, file_id, source_path, destination_path "
        "FROM organise_plan_items WHERE plan_id = ? AND executed = 0;";
    sqlite3_stmt *istmt = NULL;
    if (sqlite3_prepare_v2(db->conn, isql, -1, &istmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(istmt, 1, plan_id);

    typedef struct {
        int64_t item_id;
        int64_t file_id;
        char    src[FM_MAX_PATH];
        char    dst[FM_MAX_PATH];
    } ExecRow;

    size_t cap = 16, cnt = 0;
    ExecRow *rows = (ExecRow *)fm_calloc(cap, sizeof(ExecRow));
    if (!rows) { sqlite3_finalize(istmt); return false; }

    while (sqlite3_step(istmt) == SQLITE_ROW) {
        if (cnt == cap) {
            cap *= 2;
            ExecRow *nr = (ExecRow *)fm_realloc(rows, cap * sizeof(ExecRow));
            if (!nr) break;
            rows = nr;
        }
        rows[cnt].item_id = sqlite3_column_int64(istmt, 0);
        rows[cnt].file_id = sqlite3_column_int64(istmt, 1);
        fm_strlcpy(rows[cnt].src, (const char *)sqlite3_column_text(istmt, 2), FM_MAX_PATH);
        fm_strlcpy(rows[cnt].dst, (const char *)sqlite3_column_text(istmt, 3), FM_MAX_PATH);
        cnt++;
    }
    sqlite3_finalize(istmt);

    int64_t moved = 0;
    for (size_t i = 0; i < cnt; i++) {
        if (!fm_db_is_path_approved(db, rows[i].src) ||
            !fm_db_is_path_approved(db, rows[i].dst)) {
            continue;
        }
        if (!fm_platform_file_exists(rows[i].src)) continue;

        char move_err[FM_MAX_ERR] = {0};
        if (fm_platform_move_file(rows[i].src, rows[i].dst, move_err, sizeof(move_err))) {
            fm_model_update_file_path_and_status(db, rows[i].file_id, rows[i].dst, "ACTIVE");
            fm_ops_record(db, ops, rows[i].file_id, plan_uid, "ORGANISE", rows[i].src, rows[i].dst);

            FmFileRecord rec;
            if (fm_model_get_file_by_id(db, rows[i].file_id, &rec)) {
                fm_history_record(db, rows[i].file_id, "MOVED", rows[i].src, rows[i].dst,
                                  rec.size_bytes, rec.modified_at, rec.sha256_hash,
                                  "Moved by approved Smart Folder Organiser plan");
            }

            sqlite3_stmt *ustmt = NULL;
            if (sqlite3_prepare_v2(db->conn, "UPDATE organise_plan_items SET executed = 1 WHERE id = ?;",
                                   -1, &ustmt, NULL) == SQLITE_OK) {
                sqlite3_bind_int64(ustmt, 1, rows[i].item_id);
                sqlite3_step(ustmt);
                sqlite3_finalize(ustmt);
            }
            moved++;
        }
    }
    fm_free((void **)&rows);

    sqlite3_stmt *upstmt = NULL;
    if (sqlite3_prepare_v2(db->conn,
            "UPDATE organise_plans SET status = 'EXECUTED', executed_at = ? WHERE id = ?;",
            -1, &upstmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(upstmt, 1, fm_platform_now_sec());
        sqlite3_bind_int64(upstmt, 2, plan_id);
        sqlite3_step(upstmt);
        sqlite3_finalize(upstmt);
    }

    if (out_moved_count) *out_moved_count = moved;
    return true;
}

bool fm_organise_plan_to_json(const FmOrganisePlan *plan, FmStrBuf *sb) {
    if (!plan || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "plan_id", plan->plan_id, true);
    fm_json_kv_str(sb, "plan_uid", plan->plan_uid, true);
    fm_json_kv_str(sb, "target_root", plan->target_root, true);
    fm_json_kv_str(sb, "strategy", plan->strategy, true);
    fm_json_kv_str(sb, "status", plan->status, true);
    fm_json_kv_bool(sb, "requires_approval", true, true);
    fm_json_kv_i64(sb, "total_moves", (int64_t)plan->item_count, true);
    fm_strbuf_append(sb, "\"preview_items\":[");
    for (size_t i = 0; i < plan->item_count; i++) {
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_strbuf_append_char(sb, '{');
        fm_json_kv_i64(sb, "file_id", plan->items[i].file_id, true);
        fm_json_kv_str(sb, "filename", plan->items[i].filename, true);
        fm_json_kv_str(sb, "source_path", plan->items[i].source_path, true);
        fm_json_kv_str(sb, "destination_path", plan->items[i].destination_path, true);
        fm_json_kv_str(sb, "category", plan->items[i].category_name, false);
        fm_strbuf_append_char(sb, '}');
    }
    fm_strbuf_append(sb, "]}");
    return true;
}
