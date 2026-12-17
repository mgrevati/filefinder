#include "history.h"
#include "json_utils.h"
#include "platform.h"
#include <string.h>

void fm_history_list_init(FmHistoryList *list) {
    if (!list) return;
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}

void fm_history_list_free(FmHistoryList *list) {
    if (!list) return;
    fm_free((void **)&list->items);
    list->count = 0;
    list->cap = 0;
}

bool fm_history_record(FmDatabase *db, int64_t file_id, const char *event_type,
                       const char *old_path, const char *new_path,
                       int64_t size_bytes, int64_t modified_at,
                       const char *sha256_hash, const char *note) {
    if (!db || !db->conn || file_id <= 0 || !event_type) return false;

    char old_fn[FM_MAX_NAME] = {0};
    char new_fn[FM_MAX_NAME] = {0};
    if (old_path && old_path[0]) fm_extract_filename(old_path, old_fn, sizeof(old_fn));
    if (new_path && new_path[0]) fm_extract_filename(new_path, new_fn, sizeof(new_fn));

    const char *sql =
        "INSERT INTO file_history (file_id, event_type, old_path, new_path, "
        "old_filename, new_filename, size_bytes, modified_at, sha256_hash, "
        "is_metadata_only, note, recorded_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, 1, ?, ?);";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;

    sqlite3_bind_int64(stmt, 1, file_id);
    sqlite3_bind_text(stmt, 2, event_type, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, old_path ? old_path : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, new_path ? new_path : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, old_fn, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, new_fn, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 7, size_bytes);
    sqlite3_bind_int64(stmt, 8, modified_at);
    sqlite3_bind_text(stmt, 9, sha256_hash ? sha256_hash : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 10, note ? note : "Metadata snapshot (not a file content backup)", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 11, fm_platform_now_sec());

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

static void push_history_row(sqlite3_stmt *stmt, FmHistoryList *out_list) {
    if (out_list->count == out_list->cap) {
        size_t ncap = out_list->cap == 0 ? 16 : out_list->cap * 2;
        FmHistoryEntry *ni = (FmHistoryEntry *)fm_realloc(out_list->items, ncap * sizeof(FmHistoryEntry));
        if (!ni) return;
        out_list->items = ni;
        out_list->cap = ncap;
    }
    FmHistoryEntry *e = &out_list->items[out_list->count++];
    memset(e, 0, sizeof(*e));
    e->id = sqlite3_column_int64(stmt, 0);
    e->file_id = sqlite3_column_int64(stmt, 1);
    fm_strlcpy(e->event_type, (const char *)sqlite3_column_text(stmt, 2), sizeof(e->event_type));
    fm_strlcpy(e->old_path, (const char *)sqlite3_column_text(stmt, 3), sizeof(e->old_path));
    fm_strlcpy(e->new_path, (const char *)sqlite3_column_text(stmt, 4), sizeof(e->new_path));
    fm_strlcpy(e->old_filename, (const char *)sqlite3_column_text(stmt, 5), sizeof(e->old_filename));
    fm_strlcpy(e->new_filename, (const char *)sqlite3_column_text(stmt, 6), sizeof(e->new_filename));
    e->size_bytes = sqlite3_column_int64(stmt, 7);
    e->modified_at = sqlite3_column_int64(stmt, 8);
    fm_strlcpy(e->sha256_hash, (const char *)sqlite3_column_text(stmt, 9), sizeof(e->sha256_hash));
    e->is_metadata_only = sqlite3_column_int(stmt, 10) != 0;
    fm_strlcpy(e->note, (const char *)sqlite3_column_text(stmt, 11), sizeof(e->note));
    e->recorded_at = sqlite3_column_int64(stmt, 12);
}

bool fm_history_get_all(FmDatabase *db, int limit, int offset, FmHistoryList *out_list) {
    if (!db || !db->conn || !out_list) return false;
    if (limit <= 0) limit = 100;
    if (offset < 0) offset = 0;

    const char *sql =
        "SELECT id, file_id, event_type, old_path, new_path, old_filename, new_filename, "
        "size_bytes, modified_at, sha256_hash, is_metadata_only, note, recorded_at "
        "FROM file_history ORDER BY recorded_at DESC, id DESC LIMIT ? OFFSET ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int(stmt, 1, limit);
    sqlite3_bind_int(stmt, 2, offset);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        push_history_row(stmt, out_list);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool fm_history_get_for_file(FmDatabase *db, int64_t file_id, int limit, FmHistoryList *out_list) {
    if (!db || !db->conn || file_id <= 0 || !out_list) return false;
    if (limit <= 0) limit = 100;

    const char *sql =
        "SELECT id, file_id, event_type, old_path, new_path, old_filename, new_filename, "
        "size_bytes, modified_at, sha256_hash, is_metadata_only, note, recorded_at "
        "FROM file_history WHERE file_id = ? ORDER BY recorded_at DESC, id DESC LIMIT ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, file_id);
    sqlite3_bind_int(stmt, 2, limit);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        push_history_row(stmt, out_list);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool fm_history_list_to_json(const FmHistoryList *list, FmStrBuf *sb) {
    if (!list || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_bool(sb, "metadata_history_only", true, true);
    fm_json_kv_i64(sb, "total", (int64_t)list->count, true);
    fm_strbuf_append(sb, "\"history\":[");
    for (size_t i = 0; i < list->count; i++) {
        const FmHistoryEntry *e = &list->items[i];
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_strbuf_append_char(sb, '{');
        fm_json_kv_i64(sb, "id", e->id, true);
        fm_json_kv_i64(sb, "file_id", e->file_id, true);
        fm_json_kv_str(sb, "event_type", e->event_type, true);
        fm_json_kv_str(sb, "old_path", e->old_path, true);
        fm_json_kv_str(sb, "new_path", e->new_path, true);
        fm_json_kv_str(sb, "old_filename", e->old_filename, true);
        fm_json_kv_str(sb, "new_filename", e->new_filename, true);
        fm_json_kv_i64(sb, "size_bytes", e->size_bytes, true);
        fm_json_kv_i64(sb, "modified_at", e->modified_at, true);
        fm_json_kv_str(sb, "sha256_hash", e->sha256_hash, true);
        fm_json_kv_bool(sb, "is_metadata_only", e->is_metadata_only, true);
        fm_json_kv_str(sb, "note", e->note, true);
        fm_json_kv_i64(sb, "recorded_at", e->recorded_at, false);
        fm_strbuf_append_char(sb, '}');
    }
    fm_strbuf_append(sb, "]}");
    return true;
}
