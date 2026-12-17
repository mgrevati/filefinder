#include "recycle_bin.h"
#include "file_model.h"
#include "history.h"
#include "json_utils.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void fm_recycle_list_init(FmRecycleList *list) {
    if (!list) return;
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}

void fm_recycle_list_free(FmRecycleList *list) {
    if (!list) return;
    fm_free((void **)&list->items);
    list->count = 0;
    list->cap = 0;
}

bool fm_recycle_move_to_bin(FmDatabase *db, FmOpManager *ops, int64_t file_id,
                            const char *reason, int64_t *out_bin_id,
                            char *err_buf, size_t err_size) {
    if (!db || !db->conn || file_id <= 0) return false;

    FmFileRecord rec;
    if (!fm_model_get_file_by_id(db, file_id, &rec)) {
        if (err_buf) snprintf(err_buf, err_size, "File ID %lld not found", (long long)file_id);
        return false;
    }
    if (strcmp(rec.status, "TRASHED") == 0) {
        if (err_buf) snprintf(err_buf, err_size, "File is already in recycle bin");
        return false;
    }
    if (!fm_db_is_path_approved(db, rec.path)) {
        if (err_buf) snprintf(err_buf, err_size, "File path is outside approved roots");
        return false;
    }
    if (!fm_platform_file_exists(rec.path)) {
        if (err_buf) snprintf(err_buf, err_size, "Source file no longer exists on disk");
        return false;
    }

    fm_platform_mkdir_p(db->trash_dir);
    char trash_canon[FM_MAX_PATH];
    if (!fm_platform_canonicalize_path(db->trash_dir, trash_canon, sizeof(trash_canon))) {
        fm_strlcpy(trash_canon, db->trash_dir, sizeof(trash_canon));
    }

    char uid[64];
    fm_generate_uid("bin", uid, sizeof(uid));
    char trash_name[FM_MAX_NAME + 80];
    snprintf(trash_name, sizeof(trash_name), "%s_%s", uid, rec.filename);

    char trash_path[FM_MAX_PATH];
    if (!fm_join_path(trash_canon, trash_name, trash_path, sizeof(trash_path))) return false;

    if (!fm_platform_move_file(rec.path, trash_path, err_buf, err_size)) {
        return false;
    }

    int64_t now = fm_platform_now_sec();
    const char *sql =
        "INSERT INTO recycle_bin (file_id, original_path, trash_path, size_bytes, reason, deleted_at, restored) "
        "VALUES (?, ?, ?, ?, ?, ?, 0);";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, rec.id);
    sqlite3_bind_text(stmt, 2, rec.path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, trash_path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 4, rec.size_bytes);
    sqlite3_bind_text(stmt, 5, reason ? reason : "Moved to Smart Recycle Bin", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 6, now);

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return false;

    int64_t bid = sqlite3_last_insert_rowid(db->conn);
    if (out_bin_id) *out_bin_id = bid;

    fm_model_update_file_status(db, rec.id, "TRASHED");
    fm_ops_record(db, ops, rec.id, uid, "TRASH", rec.path, trash_path);
    fm_history_record(db, rec.id, "DELETED", rec.path, trash_path,
                      rec.size_bytes, rec.modified_at, rec.sha256_hash,
                      "Moved to controlled Smart Recycle Bin (reversible)");
    return true;
}

bool fm_recycle_list(FmDatabase *db, FmRecycleList *out_list) {
    if (!db || !db->conn || !out_list) return false;

    const char *sql =
        "SELECT rb.id, rb.file_id, f.filename, rb.original_path, rb.trash_path, "
        "rb.size_bytes, rb.reason, rb.deleted_at, rb.restored "
        "FROM recycle_bin rb "
        "JOIN files f ON rb.file_id = f.id "
        "WHERE rb.restored = 0 "
        "ORDER BY rb.deleted_at DESC, rb.id DESC;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        if (out_list->count == out_list->cap) {
            size_t ncap = out_list->cap == 0 ? 16 : out_list->cap * 2;
            FmRecycleItem *ni = (FmRecycleItem *)fm_realloc(out_list->items, ncap * sizeof(FmRecycleItem));
            if (!ni) break;
            out_list->items = ni;
            out_list->cap = ncap;
        }
        FmRecycleItem *it = &out_list->items[out_list->count++];
        memset(it, 0, sizeof(*it));
        it->id = sqlite3_column_int64(stmt, 0);
        it->file_id = sqlite3_column_int64(stmt, 1);
        fm_strlcpy(it->filename, (const char *)sqlite3_column_text(stmt, 2), sizeof(it->filename));
        fm_strlcpy(it->original_path, (const char *)sqlite3_column_text(stmt, 3), sizeof(it->original_path));
        fm_strlcpy(it->trash_path, (const char *)sqlite3_column_text(stmt, 4), sizeof(it->trash_path));
        it->size_bytes = sqlite3_column_int64(stmt, 5);
        fm_strlcpy(it->reason, (const char *)sqlite3_column_text(stmt, 6), sizeof(it->reason));
        it->deleted_at = sqlite3_column_int64(stmt, 7);
        it->restored = sqlite3_column_int(stmt, 8) != 0;
    }
    sqlite3_finalize(stmt);
    return true;
}

bool fm_recycle_restore(FmDatabase *db, FmOpManager *ops, int64_t bin_id,
                        bool rename_on_conflict, bool *out_conflict,
                        char *out_restored_path, size_t out_size,
                        char *err_buf, size_t err_size) {
    if (!db || !db->conn || bin_id <= 0) return false;
    if (out_conflict) *out_conflict = false;

    const char *sql =
        "SELECT rb.file_id, rb.original_path, rb.trash_path, rb.restored "
        "FROM recycle_bin rb WHERE rb.id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, bin_id);

    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        if (err_buf) snprintf(err_buf, err_size, "Recycle bin entry %lld not found", (long long)bin_id);
        return false;
    }
    int64_t file_id = sqlite3_column_int64(stmt, 0);
    char orig_path[FM_MAX_PATH], trash_path[FM_MAX_PATH];
    fm_strlcpy(orig_path, (const char *)sqlite3_column_text(stmt, 1), sizeof(orig_path));
    fm_strlcpy(trash_path, (const char *)sqlite3_column_text(stmt, 2), sizeof(trash_path));
    int restored = sqlite3_column_int(stmt, 3);
    sqlite3_finalize(stmt);

    if (restored != 0) {
        if (err_buf) snprintf(err_buf, err_size, "Entry already restored");
        return false;
    }
    if (!fm_platform_file_exists(trash_path)) {
        if (err_buf) snprintf(err_buf, err_size, "Trash payload missing from disk: %s", trash_path);
        return false;
    }
    if (!fm_db_is_path_approved(db, orig_path)) {
        if (err_buf) snprintf(err_buf, err_size, "Original path outside approved roots");
        return false;
    }

    char target_path[FM_MAX_PATH];
    fm_strlcpy(target_path, orig_path, sizeof(target_path));

    if (fm_platform_file_exists(target_path)) {
        if (!rename_on_conflict) {
            if (out_conflict) *out_conflict = true;
            if (err_buf) snprintf(err_buf, err_size, "Restoration conflict: file already exists at %s", target_path);
            return false;
        }
        char parent[FM_MAX_PATH], fname[FM_MAX_NAME], ext[32];
        fm_extract_parent_dir(orig_path, parent, sizeof(parent));
        fm_extract_filename(orig_path, fname, sizeof(fname));
        fm_extract_extension(fname, ext, sizeof(ext));
        int idx = 1;
        do {
            char alt[FM_MAX_NAME];
            if (ext[0]) {
                size_t stem = strlen(fname) - strlen(ext) - 1;
                snprintf(alt, sizeof(alt), "%.*s_restored_%d.%s", (int)stem, fname, idx++, ext);
            } else {
                snprintf(alt, sizeof(alt), "%s_restored_%d", fname, idx++);
            }
            fm_join_path(parent, alt, target_path, sizeof(target_path));
        } while (fm_platform_file_exists(target_path));
    }

    if (!fm_platform_move_file(trash_path, target_path, err_buf, err_size)) {
        return false;
    }

    sqlite3_stmt *ustmt = NULL;
    if (sqlite3_prepare_v2(db->conn,
            "UPDATE recycle_bin SET restored = 1, restored_at = ? WHERE id = ?;",
            -1, &ustmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(ustmt, 1, fm_platform_now_sec());
        sqlite3_bind_int64(ustmt, 2, bin_id);
        sqlite3_step(ustmt);
        sqlite3_finalize(ustmt);
    }

    fm_model_update_file_path_and_status(db, file_id, target_path, "ACTIVE");
    fm_ops_record(db, ops, file_id, "", "RESTORE", trash_path, target_path);

    FmFileRecord rec;
    if (fm_model_get_file_by_id(db, file_id, &rec)) {
        fm_history_record(db, file_id, "RESTORED", trash_path, target_path,
                          rec.size_bytes, rec.modified_at, rec.sha256_hash,
                          "Restored from Smart Recycle Bin");
    }

    if (out_restored_path && out_size > 0) {
        fm_strlcpy(out_restored_path, target_path, out_size);
    }
    return true;
}

bool fm_recycle_purge(FmDatabase *db, int64_t bin_id, bool confirmed,
                      char *err_buf, size_t err_size) {
    if (!db || !db->conn || bin_id <= 0) return false;
    if (!confirmed) {
        if (err_buf) snprintf(err_buf, err_size, "Permanent deletion requires explicit confirm=true");
        return false;
    }

    const char *sql = "SELECT file_id, trash_path FROM recycle_bin WHERE id = ? AND restored = 0;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, bin_id);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        if (err_buf) snprintf(err_buf, err_size, "Active recycle bin item not found");
        return false;
    }
    int64_t file_id = sqlite3_column_int64(stmt, 0);
    char trash_path[FM_MAX_PATH];
    fm_strlcpy(trash_path, (const char *)sqlite3_column_text(stmt, 1), sizeof(trash_path));
    sqlite3_finalize(stmt);

    if (fm_platform_file_exists(trash_path)) {
        if (!fm_platform_delete_file(trash_path, err_buf, err_size)) {
            return false;
        }
    }

    sqlite3_stmt *dstmt = NULL;
    if (sqlite3_prepare_v2(db->conn, "DELETE FROM recycle_bin WHERE id = ?;", -1, &dstmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(dstmt, 1, bin_id);
        sqlite3_step(dstmt);
        sqlite3_finalize(dstmt);
    }
    fm_model_delete_file(db, file_id);
    return true;
}

bool fm_recycle_list_to_json(const FmRecycleList *list, FmStrBuf *sb) {
    if (!list || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "total", (int64_t)list->count, true);
    fm_strbuf_append(sb, "\"items\":[");
    for (size_t i = 0; i < list->count; i++) {
        const FmRecycleItem *it = &list->items[i];
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_strbuf_append_char(sb, '{');
        fm_json_kv_i64(sb, "bin_id", it->id, true);
        fm_json_kv_i64(sb, "file_id", it->file_id, true);
        fm_json_kv_str(sb, "filename", it->filename, true);
        fm_json_kv_str(sb, "original_path", it->original_path, true);
        fm_json_kv_str(sb, "trash_path", it->trash_path, true);
        fm_json_kv_i64(sb, "size_bytes", it->size_bytes, true);
        fm_json_kv_str(sb, "reason", it->reason, true);
        fm_json_kv_i64(sb, "deleted_at", it->deleted_at, true);
        fm_json_kv_bool(sb, "restored", it->restored, false);
        fm_strbuf_append_char(sb, '}');
    }
    fm_strbuf_append(sb, "]}");
    return true;
}
