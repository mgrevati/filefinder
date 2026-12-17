#include "search.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_file_by_size(const void *a, const void *b) {
    const FmFileRecord *fa = (const FmFileRecord *)a;
    const FmFileRecord *fb = (const FmFileRecord *)b;
    if (fa->size_bytes < fb->size_bytes) return -1;
    if (fa->size_bytes > fb->size_bytes) return 1;
    return 0;
}

bool fm_search_index_init(FmSearchIndex *idx) {
    if (!idx) return false;
    memset(idx, 0, sizeof(*idx));
    if (!fm_trie_init(&idx->filename_trie)) return false;
    if (!fm_ht_init(&idx->path_table, 128, NULL)) {
        fm_trie_destroy(&idx->filename_trie);
        return false;
    }
    fm_avl_init(&idx->id_tree, free);
    if (!fm_array_init(&idx->sorted_by_size, 64)) {
        fm_ht_destroy(&idx->path_table);
        fm_trie_destroy(&idx->filename_trie);
        fm_avl_destroy(&idx->id_tree);
        return false;
    }
    idx->initialized = true;
    return true;
}

void fm_search_index_destroy(FmSearchIndex *idx) {
    if (!idx || !idx->initialized) return;
    fm_trie_destroy(&idx->filename_trie);
    fm_ht_destroy(&idx->path_table);
    fm_array_destroy(&idx->sorted_by_size, NULL); /* records owned by id_tree */
    fm_avl_destroy(&idx->id_tree);
    idx->initialized = false;
}

bool fm_search_index_rebuild(FmSearchIndex *idx, FmDatabase *db) {
    if (!idx || !db || !db->conn) return false;
    if (idx->initialized) {
        fm_search_index_destroy(idx);
    }
    if (!fm_search_index_init(idx)) return false;

    FmFileList all;
    fm_file_list_init(&all);
    if (!fm_model_list_files(db, "ACTIVE", 0, 50000, 0, &all, NULL)) {
        fm_file_list_free(&all);
        return false;
    }

    for (size_t i = 0; i < all.count; i++) {
        FmFileRecord *copy = (FmFileRecord *)fm_malloc(sizeof(FmFileRecord));
        if (!copy) continue;
        *copy = all.items[i];

        fm_avl_insert(&idx->id_tree, copy->id, copy);
        fm_ht_insert(&idx->path_table, copy->path, copy);
        fm_trie_insert(&idx->filename_trie, copy->filename, copy->id);
        fm_array_push(&idx->sorted_by_size, copy);
    }

    fm_array_sort(&idx->sorted_by_size, cmp_file_by_size);
    fm_file_list_free(&all);
    FM_LOGI("SEARCH", "Rebuilt in-memory index: %zu files", idx->id_tree.count);
    return true;
}

size_t fm_search_suggest(const FmSearchIndex *idx, const char *prefix,
                         char **out_names, int64_t *out_ids, size_t max_results) {
    if (!idx || !idx->initialized || !prefix || !out_names || max_results == 0) return 0;
    return fm_trie_autocomplete(&idx->filename_trie, prefix, out_names, out_ids, max_results);
}

const FmFileRecord *fm_search_lookup_by_path(const FmSearchIndex *idx, const char *path) {
    if (!idx || !idx->initialized || !path) return NULL;
    return (const FmFileRecord *)fm_ht_get(&idx->path_table, path);
}

const FmFileRecord *fm_search_lookup_by_id(const FmSearchIndex *idx, int64_t file_id) {
    if (!idx || !idx->initialized || file_id <= 0) return NULL;
    return (const FmFileRecord *)fm_avl_search(&idx->id_tree, file_id);
}

bool fm_search_query(FmDatabase *db, const FmSearchFilter *filter,
                     FmFileList *out_results, int64_t *out_total) {
    if (!db || !db->conn || !filter || !out_results) return false;

    int limit = filter->limit > 0 ? filter->limit : 100;
    int offset = filter->offset >= 0 ? filter->offset : 0;

    FmStrBuf sql;
    fm_strbuf_init(&sql, 512);
    fm_strbuf_append(&sql,
        "SELECT DISTINCT f.id, f.file_uid, f.filename, f.extension, f.path, f.parent_dir, "
        "f.size_bytes, f.category_id, COALESCE(c.name, 'Other Files'), f.created_at, "
        "f.modified_at, f.accessed_at, f.indexed_at, f.last_verified_at, "
        "f.access_count, f.is_symlink, f.status, COALESCE(h.sha256_hash, '') "
        "FROM files f "
        "LEFT JOIN file_categories c ON f.category_id = c.id "
        "LEFT JOIN file_hashes h ON f.id = h.file_id "
        "LEFT JOIN file_tags t ON f.id = t.file_id "
        "WHERE f.status = 'ACTIVE'");

    if (filter->filename[0]) {
        fm_strbuf_append(&sql, " AND f.filename LIKE ? COLLATE NOCASE");
    }
    if (filter->extension[0]) {
        fm_strbuf_append(&sql, " AND LOWER(f.extension) = LOWER(?)");
    }
    if (filter->keyword[0]) {
        fm_strbuf_append(&sql, " AND (f.filename LIKE ? COLLATE NOCASE OR f.path LIKE ? COLLATE NOCASE OR t.tag LIKE ? COLLATE NOCASE)");
    }
    if (filter->category[0]) {
        fm_strbuf_append(&sql, " AND LOWER(c.name) = LOWER(?)");
    }
    if (filter->min_size >= 0) {
        fm_strbuf_append(&sql, " AND f.size_bytes >= ?");
    }
    if (filter->max_size >= 0) {
        fm_strbuf_append(&sql, " AND f.size_bytes <= ?");
    }
    if (filter->modified_after > 0) {
        fm_strbuf_append(&sql, " AND f.modified_at >= ?");
    }
    if (filter->modified_before > 0) {
        fm_strbuf_append(&sql, " AND f.modified_at <= ?");
    }
    fm_strbuf_append(&sql, " ORDER BY f.modified_at DESC, f.id DESC LIMIT ? OFFSET ?;");

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql.data, -1, &stmt, NULL) != SQLITE_OK) {
        fm_strbuf_free(&sql);
        return false;
    }

    int p = 1;
    char fn_like[FM_MAX_NAME + 4] = {0};
    char kw_like[160] = {0};

    if (filter->filename[0]) {
        snprintf(fn_like, sizeof(fn_like), "%%%s%%", filter->filename);
        sqlite3_bind_text(stmt, p++, fn_like, -1, SQLITE_TRANSIENT);
    }
    if (filter->extension[0]) {
        const char *ext = filter->extension[0] == '.' ? filter->extension + 1 : filter->extension;
        sqlite3_bind_text(stmt, p++, ext, -1, SQLITE_TRANSIENT);
    }
    if (filter->keyword[0]) {
        snprintf(kw_like, sizeof(kw_like), "%%%s%%", filter->keyword);
        sqlite3_bind_text(stmt, p++, kw_like, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, p++, kw_like, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, p++, kw_like, -1, SQLITE_TRANSIENT);
    }
    if (filter->category[0]) {
        sqlite3_bind_text(stmt, p++, filter->category, -1, SQLITE_TRANSIENT);
    }
    if (filter->min_size >= 0) {
        sqlite3_bind_int64(stmt, p++, filter->min_size);
    }
    if (filter->max_size >= 0) {
        sqlite3_bind_int64(stmt, p++, filter->max_size);
    }
    if (filter->modified_after > 0) {
        sqlite3_bind_int64(stmt, p++, filter->modified_after);
    }
    if (filter->modified_before > 0) {
        sqlite3_bind_int64(stmt, p++, filter->modified_before);
    }
    sqlite3_bind_int(stmt, p++, limit);
    sqlite3_bind_int(stmt, p++, offset);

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
        fm_file_list_push(out_results, &rec);
    }
    sqlite3_finalize(stmt);
    fm_strbuf_free(&sql);

    if (out_total) *out_total = (int64_t)out_results->count;
    return true;
}
