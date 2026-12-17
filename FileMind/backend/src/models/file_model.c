#include "file_model.h"
#include "json_utils.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void fm_file_list_init(FmFileList *list) {
    if (!list) return;
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}

bool fm_file_list_push(FmFileList *list, const FmFileRecord *rec) {
    if (!list || !rec) return false;
    if (list->count == list->cap) {
        size_t ncap = list->cap == 0 ? 16 : list->cap * 2;
        FmFileRecord *nitems = (FmFileRecord *)fm_realloc(list->items, ncap * sizeof(FmFileRecord));
        if (!nitems) return false;
        list->items = nitems;
        list->cap = ncap;
    }
    list->items[list->count++] = *rec;
    return true;
}

void fm_file_list_free(FmFileList *list) {
    if (!list) return;
    fm_free((void **)&list->items);
    list->count = 0;
    list->cap = 0;
}

const char *fm_model_category_name(int category_id) {
    switch (category_id) {
        case FM_CAT_DOCUMENTS:   return "Documents";
        case FM_CAT_PDFS:        return "PDFs";
        case FM_CAT_IMAGES:      return "Images";
        case FM_CAT_VIDEOS:      return "Videos";
        case FM_CAT_AUDIO:       return "Audio";
        case FM_CAT_SOURCE_CODE: return "Source Code";
        case FM_CAT_ARCHIVES:    return "Archives";
        default:                 return "Other Files";
    }
}

int fm_model_category_id(const char *name) {
    if (!name) return FM_CAT_OTHER;
    if (fm_strcasecmp(name, "Documents") == 0)   return FM_CAT_DOCUMENTS;
    if (fm_strcasecmp(name, "PDFs") == 0)        return FM_CAT_PDFS;
    if (fm_strcasecmp(name, "Images") == 0)      return FM_CAT_IMAGES;
    if (fm_strcasecmp(name, "Videos") == 0)      return FM_CAT_VIDEOS;
    if (fm_strcasecmp(name, "Audio") == 0)       return FM_CAT_AUDIO;
    if (fm_strcasecmp(name, "Source Code") == 0) return FM_CAT_SOURCE_CODE;
    if (fm_strcasecmp(name, "Archives") == 0)    return FM_CAT_ARCHIVES;
    return FM_CAT_OTHER;
}

static void populate_file_from_stmt(sqlite3_stmt *stmt, FmFileRecord *rec) {
    memset(rec, 0, sizeof(*rec));
    rec->id = sqlite3_column_int64(stmt, 0);
    const char *uid = (const char *)sqlite3_column_text(stmt, 1);
    const char *fn  = (const char *)sqlite3_column_text(stmt, 2);
    const char *ext = (const char *)sqlite3_column_text(stmt, 3);
    const char *pth = (const char *)sqlite3_column_text(stmt, 4);
    const char *par = (const char *)sqlite3_column_text(stmt, 5);
    fm_strlcpy(rec->file_uid, uid ? uid : "", sizeof(rec->file_uid));
    fm_strlcpy(rec->filename, fn ? fn : "", sizeof(rec->filename));
    fm_strlcpy(rec->extension, ext ? ext : "", sizeof(rec->extension));
    fm_strlcpy(rec->path, pth ? pth : "", sizeof(rec->path));
    fm_strlcpy(rec->parent_dir, par ? par : "", sizeof(rec->parent_dir));

    rec->size_bytes       = sqlite3_column_int64(stmt, 6);
    rec->category_id      = sqlite3_column_int(stmt, 7);
    const char *cname     = (const char *)sqlite3_column_text(stmt, 8);
    fm_strlcpy(rec->category_name, cname ? cname : fm_model_category_name(rec->category_id), sizeof(rec->category_name));
    rec->created_at       = sqlite3_column_int64(stmt, 9);
    rec->modified_at      = sqlite3_column_int64(stmt, 10);
    rec->accessed_at      = sqlite3_column_int64(stmt, 11);
    rec->indexed_at       = sqlite3_column_int64(stmt, 12);
    rec->last_verified_at = sqlite3_column_int64(stmt, 13);
    rec->access_count     = sqlite3_column_int64(stmt, 14);
    rec->is_symlink       = sqlite3_column_int(stmt, 15) != 0;
    const char *st        = (const char *)sqlite3_column_text(stmt, 16);
    fm_strlcpy(rec->status, st ? st : "ACTIVE", sizeof(rec->status));
    const char *hash      = (const char *)sqlite3_column_text(stmt, 17);
    fm_strlcpy(rec->sha256_hash, hash ? hash : "", sizeof(rec->sha256_hash));
}

#define FILE_SELECT_COLS \
    "SELECT f.id, f.file_uid, f.filename, f.extension, f.path, f.parent_dir, " \
    "f.size_bytes, f.category_id, c.name, f.created_at, f.modified_at, f.accessed_at, " \
    "f.indexed_at, f.last_verified_at, f.access_count, f.is_symlink, f.status, " \
    "COALESCE(h.sha256_hash, '') " \
    "FROM files f " \
    "LEFT JOIN file_categories c ON f.category_id = c.id " \
    "LEFT JOIN file_hashes h ON f.id = h.file_id "

bool fm_model_get_file_by_id(FmDatabase *db, int64_t id, FmFileRecord *out_rec) {
    if (!db || !db->conn || !out_rec || id <= 0) return false;
    const char *sql = FILE_SELECT_COLS "WHERE f.id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, id);

    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        populate_file_from_stmt(stmt, out_rec);
        found = true;
    }
    sqlite3_finalize(stmt);
    return found;
}

bool fm_model_get_file_by_path(FmDatabase *db, const char *path, FmFileRecord *out_rec) {
    if (!db || !db->conn || !path || !out_rec) return false;
    const char *sql = FILE_SELECT_COLS "WHERE f.path = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_text(stmt, 1, path, -1, SQLITE_TRANSIENT);

    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        populate_file_from_stmt(stmt, out_rec);
        found = true;
    }
    sqlite3_finalize(stmt);
    return found;
}

bool fm_model_upsert_file(FmDatabase *db, FmFileRecord *rec, bool *out_inserted, bool *out_updated) {
    if (!db || !db->conn || !rec) return false;
    if (out_inserted) *out_inserted = false;
    if (out_updated) *out_updated = false;

    FmFileRecord existing;
    bool exists = fm_model_get_file_by_path(db, rec->path, &existing);
    int64_t now = fm_platform_now_sec();

    if (!exists) {
        if (rec->file_uid[0] == '\0') {
            fm_generate_uid("file", rec->file_uid, sizeof(rec->file_uid));
        }
        if (rec->status[0] == '\0') fm_strlcpy(rec->status, "ACTIVE", sizeof(rec->status));
        rec->indexed_at = now;
        rec->last_verified_at = now;

        const char *ins_sql =
            "INSERT INTO files (file_uid, filename, extension, path, parent_dir, size_bytes, "
            "category_id, created_at, modified_at, accessed_at, indexed_at, last_verified_at, "
            "access_count, is_symlink, status) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";

        sqlite3_stmt *stmt = NULL;
        if (sqlite3_prepare_v2(db->conn, ins_sql, -1, &stmt, NULL) != SQLITE_OK) return false;

        sqlite3_bind_text(stmt, 1, rec->file_uid, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, rec->filename, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, rec->extension, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, rec->path, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, rec->parent_dir, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 6, rec->size_bytes);
        sqlite3_bind_int(stmt, 7, rec->category_id > 0 ? rec->category_id : FM_CAT_OTHER);
        sqlite3_bind_int64(stmt, 8, rec->created_at);
        sqlite3_bind_int64(stmt, 9, rec->modified_at);
        sqlite3_bind_int64(stmt, 10, rec->accessed_at);
        sqlite3_bind_int64(stmt, 11, rec->indexed_at);
        sqlite3_bind_int64(stmt, 12, rec->last_verified_at);
        sqlite3_bind_int64(stmt, 13, rec->access_count);
        sqlite3_bind_int(stmt, 14, rec->is_symlink ? 1 : 0);
        sqlite3_bind_text(stmt, 15, rec->status, -1, SQLITE_TRANSIENT);

        int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) return false;

        rec->id = sqlite3_last_insert_rowid(db->conn);
        fm_strlcpy(rec->category_name, fm_model_category_name(rec->category_id), sizeof(rec->category_name));
        if (out_inserted) *out_inserted = true;
        return true;
    }

    /* Incremental indexing check: skip heavy update if size, mtime, status unchanged */
    rec->id = existing.id;
    fm_strlcpy(rec->file_uid, existing.file_uid, sizeof(rec->file_uid));
    fm_strlcpy(rec->sha256_hash, existing.sha256_hash, sizeof(rec->sha256_hash));
    if (existing.size_bytes == rec->size_bytes &&
        existing.modified_at == rec->modified_at &&
        existing.category_id == rec->category_id &&
        strcmp(existing.status, "ACTIVE") == 0) {
        fm_model_touch_verified(db, existing.id, now);
        return true;
    }

    const char *upd_sql =
        "UPDATE files SET filename = ?, extension = ?, parent_dir = ?, size_bytes = ?, "
        "category_id = ?, modified_at = ?, accessed_at = ?, indexed_at = ?, "
        "last_verified_at = ?, is_symlink = ?, status = 'ACTIVE' WHERE id = ?;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, upd_sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_text(stmt, 1, rec->filename, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, rec->extension, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, rec->parent_dir, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 4, rec->size_bytes);
    sqlite3_bind_int(stmt, 5, rec->category_id > 0 ? rec->category_id : FM_CAT_OTHER);
    sqlite3_bind_int64(stmt, 6, rec->modified_at);
    sqlite3_bind_int64(stmt, 7, rec->accessed_at);
    sqlite3_bind_int64(stmt, 8, now);
    sqlite3_bind_int64(stmt, 9, now);
    sqlite3_bind_int(stmt, 10, rec->is_symlink ? 1 : 0);
    sqlite3_bind_int64(stmt, 11, existing.id);

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return false;

    fm_strlcpy(rec->category_name, fm_model_category_name(rec->category_id), sizeof(rec->category_name));
    if (out_updated) *out_updated = true;
    return true;
}

bool fm_model_list_files(FmDatabase *db, const char *status_filter, int category_id,
                         int limit, int offset, FmFileList *out_list, int64_t *out_total) {
    if (!db || !db->conn || !out_list) return false;
    if (limit <= 0) limit = 100;
    if (offset < 0) offset = 0;

    const char *st = (status_filter && status_filter[0]) ? status_filter : "ACTIVE";
    bool all_status = (fm_strcasecmp(st, "ALL") == 0);

    if (out_total) {
        const char *cnt_sql =
            "SELECT COUNT(*) FROM files f "
            "WHERE (? = 1 OR f.status = ?) AND (? <= 0 OR f.category_id = ?);";
        sqlite3_stmt *cstmt = NULL;
        if (sqlite3_prepare_v2(db->conn, cnt_sql, -1, &cstmt, NULL) == SQLITE_OK) {
            sqlite3_bind_int(cstmt, 1, all_status ? 1 : 0);
            sqlite3_bind_text(cstmt, 2, st, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(cstmt, 3, category_id);
            sqlite3_bind_int(cstmt, 4, category_id);
            if (sqlite3_step(cstmt) == SQLITE_ROW) {
                *out_total = sqlite3_column_int64(cstmt, 0);
            }
            sqlite3_finalize(cstmt);
        }
    }

    const char *sql =
        FILE_SELECT_COLS
        "WHERE (? = 1 OR f.status = ?) AND (? <= 0 OR f.category_id = ?) "
        "ORDER BY f.modified_at DESC, f.id DESC LIMIT ? OFFSET ?;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int(stmt, 1, all_status ? 1 : 0);
    sqlite3_bind_text(stmt, 2, st, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 3, category_id);
    sqlite3_bind_int(stmt, 4, category_id);
    sqlite3_bind_int(stmt, 5, limit);
    sqlite3_bind_int(stmt, 6, offset);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        FmFileRecord rec;
        populate_file_from_stmt(stmt, &rec);
        fm_file_list_push(out_list, &rec);
    }
    sqlite3_finalize(stmt);
    return true;
}

bool fm_model_update_file_path_and_status(FmDatabase *db, int64_t id,
                                          const char *new_path, const char *new_status) {
    if (!db || !db->conn || id <= 0 || !new_path || !new_status) return false;

    char filename[FM_MAX_NAME], ext[32], parent[FM_MAX_PATH];
    fm_extract_filename(new_path, filename, sizeof(filename));
    fm_extract_extension(filename, ext, sizeof(ext));
    fm_extract_parent_dir(new_path, parent, sizeof(parent));

    const char *sql =
        "UPDATE files SET path = ?, filename = ?, extension = ?, parent_dir = ?, "
        "status = ?, last_verified_at = ? WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;

    sqlite3_bind_text(stmt, 1, new_path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, filename, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, ext, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, parent, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, new_status, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 6, fm_platform_now_sec());
    sqlite3_bind_int64(stmt, 7, id);

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_model_update_file_status(FmDatabase *db, int64_t id, const char *new_status) {
    if (!db || !db->conn || id <= 0 || !new_status) return false;
    const char *sql = "UPDATE files SET status = ?, last_verified_at = ? WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_text(stmt, 1, new_status, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 2, fm_platform_now_sec());
    sqlite3_bind_int64(stmt, 3, id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_model_touch_verified(FmDatabase *db, int64_t id, int64_t now_ts) {
    if (!db || !db->conn || id <= 0) return false;
    const char *sql = "UPDATE files SET last_verified_at = ? WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, now_ts);
    sqlite3_bind_int64(stmt, 2, id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_model_increment_access(FmDatabase *db, int64_t id) {
    if (!db || !db->conn || id <= 0) return false;
    const char *sql = "UPDATE files SET access_count = access_count + 1, accessed_at = ? WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, fm_platform_now_sec());
    sqlite3_bind_int64(stmt, 2, id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_model_delete_file(FmDatabase *db, int64_t id) {
    if (!db || !db->conn || id <= 0) return false;
    const char *sql = "DELETE FROM files WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_model_upsert_hash(FmDatabase *db, int64_t file_id, const char *sha256_hex) {
    if (!db || !db->conn || file_id <= 0 || !sha256_hex) return false;
    const char *sql =
        "INSERT INTO file_hashes (file_id, sha256_hash, hashed_at) VALUES (?, ?, ?) "
        "ON CONFLICT(file_id) DO UPDATE SET sha256_hash = excluded.sha256_hash, hashed_at = excluded.hashed_at;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, file_id);
    sqlite3_bind_text(stmt, 2, sha256_hex, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 3, fm_platform_now_sec());
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_model_add_tag(FmDatabase *db, int64_t file_id, const char *tag, const char *source) {
    if (!db || !db->conn || file_id <= 0 || !tag || tag[0] == '\0') return false;
    char norm[128];
    fm_strlcpy(norm, tag, sizeof(norm));
    fm_trim(norm);
    fm_strtolower(norm);
    if (norm[0] == '\0') return false;

    const char *sql =
        "INSERT OR IGNORE INTO file_tags (file_id, tag, source, created_at) VALUES (?, ?, ?, ?);";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, file_id);
    sqlite3_bind_text(stmt, 2, norm, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, source ? source : "AUTO", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 4, fm_platform_now_sec());
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_model_get_tags(FmDatabase *db, int64_t file_id, char ***out_tags, size_t *out_count) {
    if (!db || !db->conn || file_id <= 0 || !out_tags || !out_count) return false;
    *out_tags = NULL;
    *out_count = 0;

    const char *sql = "SELECT tag FROM file_tags WHERE file_id = ? ORDER BY tag ASC;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, file_id);

    size_t cap = 8;
    char **tags = (char **)fm_calloc(cap, sizeof(char *));
    if (!tags) { sqlite3_finalize(stmt); return false; }

    size_t cnt = 0;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *t = (const char *)sqlite3_column_text(stmt, 0);
        if (!t) continue;
        if (cnt == cap) {
            cap *= 2;
            char **nt = (char **)fm_realloc(tags, cap * sizeof(char *));
            if (!nt) {
                fm_model_free_tags(tags, cnt);
                sqlite3_finalize(stmt);
                return false;
            }
            tags = nt;
        }
        tags[cnt++] = fm_strdup(t);
    }
    sqlite3_finalize(stmt);
    *out_tags = tags;
    *out_count = cnt;
    return true;
}

void fm_model_free_tags(char **tags, size_t count) {
    if (!tags) return;
    for (size_t i = 0; i < count; i++) fm_free((void **)&tags[i]);
    fm_free((void **)&tags);
}

bool fm_model_file_to_json(const FmFileRecord *rec, FmStrBuf *sb) {
    if (!rec || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "id", rec->id, true);
    fm_json_kv_str(sb, "file_uid", rec->file_uid, true);
    fm_json_kv_str(sb, "filename", rec->filename, true);
    fm_json_kv_str(sb, "extension", rec->extension, true);
    fm_json_kv_str(sb, "path", rec->path, true);
    fm_json_kv_str(sb, "parent_dir", rec->parent_dir, true);
    fm_json_kv_i64(sb, "size_bytes", rec->size_bytes, true);
    fm_json_kv_i64(sb, "category_id", rec->category_id, true);
    fm_json_kv_str(sb, "category", rec->category_name, true);
    fm_json_kv_i64(sb, "created_at", rec->created_at, true);
    fm_json_kv_i64(sb, "modified_at", rec->modified_at, true);
    fm_json_kv_i64(sb, "accessed_at", rec->accessed_at, true);
    fm_json_kv_i64(sb, "indexed_at", rec->indexed_at, true);
    fm_json_kv_i64(sb, "access_count", rec->access_count, true);
    fm_json_kv_bool(sb, "is_symlink", rec->is_symlink, true);
    fm_json_kv_str(sb, "status", rec->status, true);
    fm_json_kv_str(sb, "sha256_hash", rec->sha256_hash, false);
    fm_strbuf_append_char(sb, '}');
    return true;
}
