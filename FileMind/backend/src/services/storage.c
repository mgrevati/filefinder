#include "storage.h"
#include "dsa_heap.h"
#include "hashing.h"
#include "json_utils.h"
#include <stdlib.h>
#include <string.h>

void fm_storage_dashboard_init(FmStorageDashboard *dash) {
    if (!dash) return;
    memset(dash, 0, sizeof(*dash));
    fm_file_list_init(&dash->largest_files);
    fm_file_list_init(&dash->recent_modified);
    fm_file_list_init(&dash->frequent_accessed);
}

void fm_storage_dashboard_free(FmStorageDashboard *dash) {
    if (!dash) return;
    fm_file_list_free(&dash->largest_files);
    fm_file_list_free(&dash->recent_modified);
    fm_file_list_free(&dash->frequent_accessed);
}

bool fm_storage_get_categories(FmDatabase *db, FmCategoryStat out_stats[8], size_t *out_count) {
    if (!db || !db->conn || !out_stats || !out_count) return false;
    *out_count = 0;

    const char *sql =
        "SELECT c.id, c.name, COUNT(f.id), COALESCE(SUM(f.size_bytes), 0) "
        "FROM file_categories c "
        "LEFT JOIN files f ON f.category_id = c.id AND f.status = 'ACTIVE' "
        "GROUP BY c.id, c.name "
        "ORDER BY c.id ASC;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;

    size_t idx = 0;
    while (sqlite3_step(stmt) == SQLITE_ROW && idx < 8) {
        out_stats[idx].category_id = sqlite3_column_int(stmt, 0);
        const char *nm = (const char *)sqlite3_column_text(stmt, 1);
        fm_strlcpy(out_stats[idx].category_name, nm ? nm : "Other Files", sizeof(out_stats[idx].category_name));
        out_stats[idx].file_count = sqlite3_column_int64(stmt, 2);
        out_stats[idx].total_bytes = sqlite3_column_int64(stmt, 3);
        idx++;
    }
    sqlite3_finalize(stmt);
    *out_count = idx;
    return true;
}

bool fm_storage_get_largest(FmDatabase *db, int limit, FmFileList *out_files) {
    if (!db || !db->conn || !out_files) return false;
    if (limit <= 0) limit = 10;

    FmFileList all;
    fm_file_list_init(&all);
    if (!fm_model_list_files(db, "ACTIVE", 0, 50000, 0, &all, NULL)) {
        fm_file_list_free(&all);
        return false;
    }

    /* Use Max-Heap keyed by size_bytes to extract Top-N largest files */
    FmHeap heap;
    if (!fm_heap_init(&heap, all.count > 8 ? all.count : 8, true)) {
        fm_file_list_free(&all);
        return false;
    }

    for (size_t i = 0; i < all.count; i++) {
        fm_heap_push(&heap, all.items[i].size_bytes, all.items[i].id, &all.items[i]);
    }

    int extracted = 0;
    FmHeapItem top;
    while (extracted < limit && fm_heap_pop(&heap, &top)) {
        const FmFileRecord *rec = (const FmFileRecord *)top.data;
        if (rec) fm_file_list_push(out_files, rec);
        extracted++;
    }

    fm_heap_destroy(&heap, NULL);
    fm_file_list_free(&all);
    return true;
}

static bool query_file_list_sql(FmDatabase *db, const char *sql, int limit, FmFileList *out_list) {
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int(stmt, 1, limit);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        FmFileRecord rec;
        memset(&rec, 0, sizeof(rec));
        rec.id = sqlite3_column_int64(stmt, 0);
        fm_strlcpy(rec.file_uid, (const char *)sqlite3_column_text(stmt, 1), sizeof(rec.file_uid));
        fm_strlcpy(rec.filename, (const char *)sqlite3_column_text(stmt, 2), sizeof(rec.filename));
        fm_strlcpy(rec.extension, (const char *)sqlite3_column_text(stmt, 3), sizeof(rec.extension));
        fm_strlcpy(rec.path, (const char *)sqlite3_column_text(stmt, 4), sizeof(rec.path));
        fm_strlcpy(rec.parent_dir, (const char *)sqlite3_column_text(stmt, 5), sizeof(rec.parent_dir));
        rec.size_bytes = sqlite3_column_int64(stmt, 6);
        rec.category_id = sqlite3_column_int(stmt, 7);
        fm_strlcpy(rec.category_name, (const char *)sqlite3_column_text(stmt, 8), sizeof(rec.category_name));
        rec.created_at = sqlite3_column_int64(stmt, 9);
        rec.modified_at = sqlite3_column_int64(stmt, 10);
        rec.accessed_at = sqlite3_column_int64(stmt, 11);
        rec.indexed_at = sqlite3_column_int64(stmt, 12);
        rec.last_verified_at = sqlite3_column_int64(stmt, 13);
        rec.access_count = sqlite3_column_int64(stmt, 14);
        rec.is_symlink = sqlite3_column_int(stmt, 15) != 0;
        fm_strlcpy(rec.status, (const char *)sqlite3_column_text(stmt, 16), sizeof(rec.status));
        fm_strlcpy(rec.sha256_hash, (const char *)sqlite3_column_text(stmt, 17), sizeof(rec.sha256_hash));
        fm_file_list_push(out_list, &rec);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool fm_storage_get_dashboard(FmDatabase *db, int top_n, FmStorageDashboard *out_dash) {
    if (!db || !db->conn || !out_dash) return false;
    if (top_n <= 0) top_n = 10;

    fm_storage_get_categories(db, out_dash->categories, &out_dash->category_count);
    for (size_t i = 0; i < out_dash->category_count; i++) {
        out_dash->total_files += out_dash->categories[i].file_count;
        out_dash->total_size_bytes += out_dash->categories[i].total_bytes;
    }

    FmDuplicateReport dups;
    if (fm_duplicates_find(db, &dups)) {
        out_dash->duplicate_file_count = dups.total_duplicate_files;
        out_dash->potential_duplicate_savings = dups.total_potential_savings;
        fm_duplicates_free(&dups);
    }

    fm_storage_get_largest(db, top_n, &out_dash->largest_files);

    const char *recent_sql =
        "SELECT f.id, f.file_uid, f.filename, f.extension, f.path, f.parent_dir, "
        "f.size_bytes, f.category_id, COALESCE(c.name, 'Other Files'), f.created_at, "
        "f.modified_at, f.accessed_at, f.indexed_at, f.last_verified_at, "
        "f.access_count, f.is_symlink, f.status, COALESCE(h.sha256_hash, '') "
        "FROM files f "
        "LEFT JOIN file_categories c ON f.category_id = c.id "
        "LEFT JOIN file_hashes h ON f.id = h.file_id "
        "WHERE f.status = 'ACTIVE' ORDER BY f.modified_at DESC LIMIT ?;";
    query_file_list_sql(db, recent_sql, top_n, &out_dash->recent_modified);

    const char *freq_sql =
        "SELECT f.id, f.file_uid, f.filename, f.extension, f.path, f.parent_dir, "
        "f.size_bytes, f.category_id, COALESCE(c.name, 'Other Files'), f.created_at, "
        "f.modified_at, f.accessed_at, f.indexed_at, f.last_verified_at, "
        "f.access_count, f.is_symlink, f.status, COALESCE(h.sha256_hash, '') "
        "FROM files f "
        "LEFT JOIN file_categories c ON f.category_id = c.id "
        "LEFT JOIN file_hashes h ON f.id = h.file_id "
        "WHERE f.status = 'ACTIVE' ORDER BY f.access_count DESC, f.accessed_at DESC LIMIT ?;";
    query_file_list_sql(db, freq_sql, top_n, &out_dash->frequent_accessed);

    return true;
}

void fm_storage_record_recent_access(FmDList *recent_lru, const FmFileRecord *rec) {
    if (!recent_lru || !rec) return;
    FmFileRecord *copy = (FmFileRecord *)fm_malloc(sizeof(FmFileRecord));
    if (!copy) return;
    *copy = *rec;
    fm_dlist_push_front(recent_lru, rec->id, copy, free);
}

static void append_file_array(FmStrBuf *sb, const FmFileList *list) {
    fm_strbuf_append_char(sb, '[');
    for (size_t i = 0; i < list->count; i++) {
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_model_file_to_json(&list->items[i], sb);
    }
    fm_strbuf_append_char(sb, ']');
}

bool fm_storage_dashboard_to_json(const FmStorageDashboard *dash, FmStrBuf *sb) {
    if (!dash || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "total_files", dash->total_files, true);
    fm_json_kv_i64(sb, "total_size_bytes", dash->total_size_bytes, true);
    fm_json_kv_i64(sb, "duplicate_file_count", dash->duplicate_file_count, true);
    fm_json_kv_i64(sb, "potential_duplicate_savings_bytes", dash->potential_duplicate_savings, true);

    fm_strbuf_append(sb, "\"categories\":[");
    for (size_t i = 0; i < dash->category_count; i++) {
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_strbuf_append_char(sb, '{');
        fm_json_kv_i64(sb, "category_id", dash->categories[i].category_id, true);
        fm_json_kv_str(sb, "name", dash->categories[i].category_name, true);
        fm_json_kv_i64(sb, "file_count", dash->categories[i].file_count, true);
        fm_json_kv_i64(sb, "total_bytes", dash->categories[i].total_bytes, false);
        fm_strbuf_append_char(sb, '}');
    }
    fm_strbuf_append(sb, "],");

    fm_strbuf_append(sb, "\"largest_files\":");
    append_file_array(sb, &dash->largest_files);
    fm_strbuf_append_char(sb, ',');

    fm_strbuf_append(sb, "\"recently_modified\":");
    append_file_array(sb, &dash->recent_modified);
    fm_strbuf_append_char(sb, ',');

    fm_strbuf_append(sb, "\"frequently_accessed\":");
    append_file_array(sb, &dash->frequent_accessed);
    fm_strbuf_append_char(sb, '}');
    return true;
}
