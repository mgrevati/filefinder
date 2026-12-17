#include "scanner.h"
#include "categorisation.h"
#include "content_search.h"
#include "dsa_queue.h"
#include "file_model.h"
#include "hashing.h"
#include "history.h"
#include "json_utils.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    FmDatabase   *db;
    FmQueue      *file_queue;
    FmScanStatus *status;
    const char   *approved_root;
    int           max_depth;
} ScanWalkCtx;

typedef struct {
    char       path[FM_MAX_PATH];
    FmFileStat st;
} QueuedFileTask;

typedef struct {
    ScanWalkCtx *walk;
    const char  *current_dir;
    int          depth;
} DirCbCtx;

static void scan_dir_recursive(ScanWalkCtx *walk, const char *dir_path, int depth);

static void on_dir_entry(const FmDirEntry *entry, void *user_data) {
    DirCbCtx *dctx = (DirCbCtx *)user_data;
    if (!entry || !dctx) return;

    /* Skip internal FileMind trash or hidden git dirs */
    if (strcmp(entry->name, ".filemind_trash") == 0 ||
        strcmp(entry->name, ".git") == 0) {
        return;
    }

    char child_path[FM_MAX_PATH];
    if (!fm_join_path(dctx->current_dir, entry->name, child_path, sizeof(child_path))) {
        return;
    }

    /* Symlink safety: canonicalize and ensure target stays within approved root */
    char canonical[FM_MAX_PATH];
    if (!fm_platform_canonicalize_path(child_path, canonical, sizeof(canonical))) {
        return;
    }
    if (entry->is_symlink && !fm_is_subpath(dctx->walk->approved_root, canonical)) {
        FM_LOGW("SCAN", "Skipping symlink pointing outside approved root: %s", child_path);
        return;
    }

    FmFileStat st;
    if (!fm_platform_stat(canonical, &st) || !st.exists) return;

    if (st.is_dir) {
        if (!entry->is_symlink) {
            scan_dir_recursive(dctx->walk, canonical, dctx->depth + 1);
        }
    } else if (st.is_file) {
        QueuedFileTask *task = (QueuedFileTask *)fm_calloc(1, sizeof(QueuedFileTask));
        if (!task) return;
        fm_strlcpy(task->path, canonical, sizeof(task->path));
        task->st = st;
        fm_queue_enqueue(dctx->walk->file_queue, task);
    }
}

static void scan_dir_recursive(ScanWalkCtx *walk, const char *dir_path, int depth) {
    if (!walk || !dir_path || depth > walk->max_depth) return;
    walk->status->dirs_scanned++;

    DirCbCtx dctx = {walk, dir_path, depth};
    fm_platform_list_dir(dir_path, on_dir_entry, &dctx);
}

static bool insert_scan_row(FmDatabase *db, FmScanStatus *st) {
    const char *sql =
        "INSERT INTO scan_history (root_path, status, started_at) VALUES (?, 'RUNNING', ?);";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_text(stmt, 1, st->root_path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 2, st->started_at);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return false;
    st->scan_id = sqlite3_last_insert_rowid(db->conn);
    return true;
}

static void update_scan_row(FmDatabase *db, const FmScanStatus *st) {
    const char *sql =
        "UPDATE scan_history SET status = ?, files_scanned = ?, files_added = ?, "
        "files_updated = ?, files_skipped = ?, dirs_scanned = ?, error_message = ?, "
        "completed_at = ? WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return;
    sqlite3_bind_text(stmt, 1, st->status, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 2, st->files_scanned);
    sqlite3_bind_int64(stmt, 3, st->files_added);
    sqlite3_bind_int64(stmt, 4, st->files_updated);
    sqlite3_bind_int64(stmt, 5, st->files_skipped);
    sqlite3_bind_int64(stmt, 6, st->dirs_scanned);
    sqlite3_bind_text(stmt, 7, st->error_message, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 8, st->completed_at);
    sqlite3_bind_int64(stmt, 9, st->scan_id);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
}

bool fm_scanner_scan(FmDatabase *db, const char *dir_path, bool compute_hashes,
                     bool extract_content, FmScanStatus *out_status) {
    if (!db || !db->conn || !dir_path) return false;

    FmScanStatus st;
    memset(&st, 0, sizeof(st));
    st.started_at = fm_platform_now_sec();
    fm_strlcpy(st.status, "RUNNING", sizeof(st.status));

    if (fm_has_path_traversal(dir_path)) {
        fm_strlcpy(st.status, "FAILED", sizeof(st.status));
        fm_strlcpy(st.error_message, "Path traversal sequence rejected", sizeof(st.error_message));
        if (out_status) *out_status = st;
        return false;
    }

    char canonical[FM_MAX_PATH];
    if (!fm_platform_canonicalize_path(dir_path, canonical, sizeof(canonical)) ||
        !fm_platform_dir_exists(canonical)) {
        fm_strlcpy(st.status, "FAILED", sizeof(st.status));
        fm_strlcpy(st.error_message, "Directory does not exist or cannot be accessed", sizeof(st.error_message));
        if (out_status) *out_status = st;
        return false;
    }
    fm_strlcpy(st.root_path, canonical, sizeof(st.root_path));

    if (!fm_db_is_path_approved(db, canonical)) {
        fm_strlcpy(st.status, "FAILED", sizeof(st.status));
        fm_strlcpy(st.error_message, "Directory is not in approved_roots", sizeof(st.error_message));
        if (out_status) *out_status = st;
        return false;
    }

    insert_scan_row(db, &st);

    FmQueue queue;
    fm_queue_init(&queue);

    ScanWalkCtx walk = {db, &queue, &st, canonical, 64};
    scan_dir_recursive(&walk, canonical, 0);

    fm_db_begin(db);
    while (!fm_queue_is_empty(&queue)) {
        QueuedFileTask *task = (QueuedFileTask *)fm_queue_dequeue(&queue);
        if (!task) continue;
        st.files_scanned++;

        FmFileRecord rec;
        memset(&rec, 0, sizeof(rec));
        fm_extract_filename(task->path, rec.filename, sizeof(rec.filename));
        fm_extract_extension(rec.filename, rec.extension, sizeof(rec.extension));
        fm_strlcpy(rec.path, task->path, sizeof(rec.path));
        fm_extract_parent_dir(task->path, rec.parent_dir, sizeof(rec.parent_dir));
        rec.size_bytes = task->st.size_bytes;
        rec.created_at = task->st.created_at;
        rec.modified_at = task->st.modified_at;
        rec.accessed_at = task->st.accessed_at;
        rec.is_symlink = task->st.is_symlink;
        rec.category_id = (int)fm_categorise_file(rec.path, rec.extension);
        fm_strlcpy(rec.category_name, fm_model_category_name(rec.category_id), sizeof(rec.category_name));
        fm_strlcpy(rec.status, "ACTIVE", sizeof(rec.status));

        bool inserted = false, updated = false;
        if (fm_model_upsert_file(db, &rec, &inserted, &updated)) {
            if (inserted) {
                st.files_added++;
                fm_categorise_extract_auto_tags(db, rec.id, rec.filename, rec.category_name);
                if (compute_hashes) {
                    char hex[65];
                    if (fm_hash_file_sha256(rec.path, hex)) {
                        fm_model_upsert_hash(db, rec.id, hex);
                        fm_strlcpy(rec.sha256_hash, hex, sizeof(rec.sha256_hash));
                    }
                }
                if (extract_content) {
                    fm_content_index_file(db, rec.id, rec.path, rec.extension);
                }
                fm_history_record(db, rec.id, "CREATED", "", rec.path,
                                  rec.size_bytes, rec.modified_at, rec.sha256_hash,
                                  "Initial index metadata snapshot");
            } else if (updated) {
                st.files_updated++;
                fm_categorise_extract_auto_tags(db, rec.id, rec.filename, rec.category_name);
                if (compute_hashes) {
                    char hex[65];
                    if (fm_hash_file_sha256(rec.path, hex)) {
                        fm_model_upsert_hash(db, rec.id, hex);
                        fm_strlcpy(rec.sha256_hash, hex, sizeof(rec.sha256_hash));
                    }
                }
                if (extract_content) {
                    fm_content_index_file(db, rec.id, rec.path, rec.extension);
                }
                fm_history_record(db, rec.id, "MODIFIED", rec.path, rec.path,
                                  rec.size_bytes, rec.modified_at, rec.sha256_hash,
                                  "Updated metadata snapshot after modification");
            } else {
                st.files_skipped++;
            }
        }
        fm_free((void **)&task);
    }
    fm_db_commit(db);
    fm_queue_destroy(&queue, free);

    st.completed_at = fm_platform_now_sec();
    fm_strlcpy(st.status, "COMPLETED", sizeof(st.status));
    update_scan_row(db, &st);

    FM_LOGI("SCAN", "Scan %lld completed: scanned=%lld added=%lld updated=%lld skipped=%lld",
            (long long)st.scan_id, (long long)st.files_scanned, (long long)st.files_added,
            (long long)st.files_updated, (long long)st.files_skipped);

    if (out_status) *out_status = st;
    return true;
}

bool fm_scanner_get_status(FmDatabase *db, FmScanStatus *out_status) {
    if (!db || !db->conn || !out_status) return false;
    memset(out_status, 0, sizeof(*out_status));
    fm_strlcpy(out_status->status, "IDLE", sizeof(out_status->status));

    const char *sql =
        "SELECT id, root_path, status, dirs_scanned, files_scanned, files_added, "
        "files_updated, files_skipped, started_at, completed_at, error_message "
        "FROM scan_history ORDER BY id DESC LIMIT 1;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out_status->scan_id       = sqlite3_column_int64(stmt, 0);
        fm_strlcpy(out_status->root_path, (const char *)sqlite3_column_text(stmt, 1), sizeof(out_status->root_path));
        fm_strlcpy(out_status->status, (const char *)sqlite3_column_text(stmt, 2), sizeof(out_status->status));
        out_status->dirs_scanned  = sqlite3_column_int64(stmt, 3);
        out_status->files_scanned = sqlite3_column_int64(stmt, 4);
        out_status->files_added   = sqlite3_column_int64(stmt, 5);
        out_status->files_updated = sqlite3_column_int64(stmt, 6);
        out_status->files_skipped = sqlite3_column_int64(stmt, 7);
        out_status->started_at    = sqlite3_column_int64(stmt, 8);
        out_status->completed_at  = sqlite3_column_int64(stmt, 9);
        fm_strlcpy(out_status->error_message, (const char *)sqlite3_column_text(stmt, 10), sizeof(out_status->error_message));
    }
    sqlite3_finalize(stmt);
    return true;
}

bool fm_scanner_status_to_json(const FmScanStatus *st, FmStrBuf *sb) {
    if (!st || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "scan_id", st->scan_id, true);
    fm_json_kv_str(sb, "root_path", st->root_path, true);
    fm_json_kv_str(sb, "status", st->status, true);
    fm_json_kv_i64(sb, "dirs_scanned", st->dirs_scanned, true);
    fm_json_kv_i64(sb, "files_scanned", st->files_scanned, true);
    fm_json_kv_i64(sb, "files_added", st->files_added, true);
    fm_json_kv_i64(sb, "files_updated", st->files_updated, true);
    fm_json_kv_i64(sb, "files_skipped", st->files_skipped, true);
    fm_json_kv_i64(sb, "started_at", st->started_at, true);
    fm_json_kv_i64(sb, "completed_at", st->completed_at, true);
    fm_json_kv_str(sb, "error_message", st->error_message, false);
    fm_strbuf_append_char(sb, '}');
    return true;
}
