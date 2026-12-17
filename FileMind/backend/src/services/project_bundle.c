#include "project_bundle.h"
#include "json_utils.h"
#include "platform.h"
#include <stdio.h>
#include <string.h>

void fm_bundle_init(FmProjectBundle *b) {
    if (!b) return;
    memset(b, 0, sizeof(*b));
    fm_file_list_init(&b->files);
}

void fm_bundle_free(FmProjectBundle *b) {
    if (!b) return;
    fm_file_list_free(&b->files);
}

void fm_bundle_list_init(FmProjectBundleList *list) {
    if (!list) return;
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}

void fm_bundle_list_free(FmProjectBundleList *list) {
    if (!list) return;
    for (size_t i = 0; i < list->count; i++) {
        fm_bundle_free(&list->items[i]);
    }
    fm_free((void **)&list->items);
    list->count = 0;
    list->cap = 0;
}

bool fm_bundle_create(FmDatabase *db, const char *name, const char *description,
                      const char *topic_keywords, const int64_t *file_ids, size_t file_count,
                      int64_t *out_bundle_id) {
    if (!db || !db->conn || !name || name[0] == '\0') return false;
    int64_t now = fm_platform_now_sec();

    const char *sql =
        "INSERT INTO project_bundles (name, description, topic_keywords, is_auto, created_at, updated_at) "
        "VALUES (?, ?, ?, 0, ?, ?);";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_text(stmt, 1, name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, description ? description : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, topic_keywords ? topic_keywords : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 4, now);
    sqlite3_bind_int64(stmt, 5, now);

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return false;

    int64_t bid = sqlite3_last_insert_rowid(db->conn);
    for (size_t i = 0; i < file_count; i++) {
        fm_bundle_add_file(db, bid, file_ids[i]);
    }
    if (out_bundle_id) *out_bundle_id = bid;
    return true;
}

bool fm_bundle_add_file(FmDatabase *db, int64_t bundle_id, int64_t file_id) {
    if (!db || !db->conn || bundle_id <= 0 || file_id <= 0) return false;
    const char *sql =
        "INSERT OR IGNORE INTO project_bundle_files (bundle_id, file_id, added_at) VALUES (?, ?, ?);";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, bundle_id);
    sqlite3_bind_int64(stmt, 2, file_id);
    sqlite3_bind_int64(stmt, 3, fm_platform_now_sec());
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_bundle_remove_file(FmDatabase *db, int64_t bundle_id, int64_t file_id) {
    if (!db || !db->conn || bundle_id <= 0 || file_id <= 0) return false;
    const char *sql = "DELETE FROM project_bundle_files WHERE bundle_id = ? AND file_id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, bundle_id);
    sqlite3_bind_int64(stmt, 2, file_id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_bundle_get(FmDatabase *db, int64_t bundle_id, FmProjectBundle *out_bundle) {
    if (!db || !db->conn || bundle_id <= 0 || !out_bundle) return false;
    fm_bundle_init(out_bundle);

    const char *sql =
        "SELECT id, name, description, topic_keywords, is_auto, created_at, updated_at "
        "FROM project_bundles WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, bundle_id);

    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return false;
    }
    out_bundle->id = sqlite3_column_int64(stmt, 0);
    fm_strlcpy(out_bundle->name, (const char *)sqlite3_column_text(stmt, 1), sizeof(out_bundle->name));
    fm_strlcpy(out_bundle->description, (const char *)sqlite3_column_text(stmt, 2), sizeof(out_bundle->description));
    fm_strlcpy(out_bundle->topic_keywords, (const char *)sqlite3_column_text(stmt, 3), sizeof(out_bundle->topic_keywords));
    out_bundle->is_auto = sqlite3_column_int(stmt, 4) != 0;
    out_bundle->created_at = sqlite3_column_int64(stmt, 5);
    out_bundle->updated_at = sqlite3_column_int64(stmt, 6);
    sqlite3_finalize(stmt);

    const char *fsql =
        "SELECT f.id FROM project_bundle_files pbf "
        "JOIN files f ON pbf.file_id = f.id "
        "WHERE pbf.bundle_id = ? AND f.status != 'TRASHED' ORDER BY f.filename ASC;";
    sqlite3_stmt *fstmt = NULL;
    if (sqlite3_prepare_v2(db->conn, fsql, -1, &fstmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(fstmt, 1, bundle_id);
        while (sqlite3_step(fstmt) == SQLITE_ROW) {
            FmFileRecord rec;
            if (fm_model_get_file_by_id(db, sqlite3_column_int64(fstmt, 0), &rec)) {
                fm_file_list_push(&out_bundle->files, &rec);
            }
        }
        sqlite3_finalize(fstmt);
    }
    out_bundle->file_count = (int64_t)out_bundle->files.count;
    return true;
}

bool fm_bundle_list(FmDatabase *db, FmProjectBundleList *out_list) {
    if (!db || !db->conn || !out_list) return false;
    const char *sql =
        "SELECT pb.id, pb.name, pb.description, pb.topic_keywords, pb.is_auto, "
        "pb.created_at, pb.updated_at, COUNT(pbf.file_id) "
        "FROM project_bundles pb "
        "LEFT JOIN project_bundle_files pbf ON pb.id = pbf.bundle_id "
        "GROUP BY pb.id ORDER BY pb.updated_at DESC, pb.id DESC;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        if (out_list->count == out_list->cap) {
            size_t ncap = out_list->cap == 0 ? 8 : out_list->cap * 2;
            FmProjectBundle *ni = (FmProjectBundle *)fm_realloc(
                out_list->items, ncap * sizeof(FmProjectBundle));
            if (!ni) break;
            out_list->items = ni;
            out_list->cap = ncap;
        }
        FmProjectBundle *b = &out_list->items[out_list->count++];
        fm_bundle_init(b);
        b->id = sqlite3_column_int64(stmt, 0);
        fm_strlcpy(b->name, (const char *)sqlite3_column_text(stmt, 1), sizeof(b->name));
        fm_strlcpy(b->description, (const char *)sqlite3_column_text(stmt, 2), sizeof(b->description));
        fm_strlcpy(b->topic_keywords, (const char *)sqlite3_column_text(stmt, 3), sizeof(b->topic_keywords));
        b->is_auto = sqlite3_column_int(stmt, 4) != 0;
        b->created_at = sqlite3_column_int64(stmt, 5);
        b->updated_at = sqlite3_column_int64(stmt, 6);
        b->file_count = sqlite3_column_int64(stmt, 7);
    }
    sqlite3_finalize(stmt);
    return true;
}

int64_t fm_bundle_auto_generate(FmDatabase *db) {
    if (!db || !db->conn) return 0;
    int64_t now = fm_platform_now_sec();
    int64_t created_or_updated = 0;

    /* Group active files sharing parent folder (virtual project collection without moving files) */
    const char *dir_sql =
        "SELECT parent_dir, COUNT(*) AS cnt FROM files "
        "WHERE status = 'ACTIVE' GROUP BY parent_dir HAVING cnt >= 2 LIMIT 20;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, dir_sql, -1, &stmt, NULL) != SQLITE_OK) return 0;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *pdir = (const char *)sqlite3_column_text(stmt, 0);
        if (!pdir || pdir[0] == '\0') continue;

        char folder_name[FM_MAX_NAME];
        fm_extract_filename(pdir, folder_name, sizeof(folder_name));
        char bname[128];
        snprintf(bname, sizeof(bname), "Auto: %s", folder_name[0] ? folder_name : "Workspace");

        const char *up_sql =
            "INSERT INTO project_bundles (name, description, topic_keywords, is_auto, created_at, updated_at) "
            "VALUES (?, 'Auto-generated virtual bundle (original files untouched)', ?, 1, ?, ?) "
            "ON CONFLICT(name) DO UPDATE SET updated_at = excluded.updated_at;";
        sqlite3_stmt *ustmt = NULL;
        if (sqlite3_prepare_v2(db->conn, up_sql, -1, &ustmt, NULL) == SQLITE_OK) {
            sqlite3_bind_text(ustmt, 1, bname, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ustmt, 2, folder_name, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(ustmt, 3, now);
            sqlite3_bind_int64(ustmt, 4, now);
            if (sqlite3_step(ustmt) == SQLITE_DONE) {
                sqlite3_finalize(ustmt);
                int64_t bid = 0;
                sqlite3_stmt *id_stmt = NULL;
                if (sqlite3_prepare_v2(db->conn, "SELECT id FROM project_bundles WHERE name = ?;",
                                       -1, &id_stmt, NULL) == SQLITE_OK) {
                    sqlite3_bind_text(id_stmt, 1, bname, -1, SQLITE_TRANSIENT);
                    if (sqlite3_step(id_stmt) == SQLITE_ROW) bid = sqlite3_column_int64(id_stmt, 0);
                    sqlite3_finalize(id_stmt);
                }
                if (bid > 0) {
                    const char *add_sql =
                        "INSERT OR IGNORE INTO project_bundle_files (bundle_id, file_id, added_at) "
                        "SELECT ?, id, ? FROM files WHERE parent_dir = ? AND status = 'ACTIVE';";
                    sqlite3_stmt *astmt = NULL;
                    if (sqlite3_prepare_v2(db->conn, add_sql, -1, &astmt, NULL) == SQLITE_OK) {
                        sqlite3_bind_int64(astmt, 1, bid);
                        sqlite3_bind_int64(astmt, 2, now);
                        sqlite3_bind_text(astmt, 3, pdir, -1, SQLITE_TRANSIENT);
                        sqlite3_step(astmt);
                        sqlite3_finalize(astmt);
                        created_or_updated++;
                    }
                }
            } else {
                sqlite3_finalize(ustmt);
            }
        }
    }
    sqlite3_finalize(stmt);
    return created_or_updated;
}

bool fm_bundle_to_json(const FmProjectBundle *b, bool include_files, FmStrBuf *sb) {
    if (!b || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "id", b->id, true);
    fm_json_kv_str(sb, "name", b->name, true);
    fm_json_kv_str(sb, "description", b->description, true);
    fm_json_kv_str(sb, "topic_keywords", b->topic_keywords, true);
    fm_json_kv_bool(sb, "is_auto", b->is_auto, true);
    fm_json_kv_i64(sb, "created_at", b->created_at, true);
    fm_json_kv_i64(sb, "updated_at", b->updated_at, true);
    fm_json_kv_i64(sb, "file_count", b->file_count, include_files);
    if (include_files) {
        fm_strbuf_append(sb, "\"files\":[");
        for (size_t i = 0; i < b->files.count; i++) {
            if (i > 0) fm_strbuf_append_char(sb, ',');
            fm_model_file_to_json(&b->files.items[i], sb);
        }
        fm_strbuf_append_char(sb, ']');
    }
    fm_strbuf_append_char(sb, '}');
    return true;
}

bool fm_bundle_list_to_json(const FmProjectBundleList *list, FmStrBuf *sb) {
    if (!list || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "total", (int64_t)list->count, true);
    fm_strbuf_append(sb, "\"bundles\":[");
    for (size_t i = 0; i < list->count; i++) {
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_bundle_to_json(&list->items[i], false, sb);
    }
    fm_strbuf_append(sb, "]}");
    return true;
}
