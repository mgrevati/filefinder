#include "database.h"
#include "platform.h"
#include "utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool fm_db_open(FmDatabase *db, const char *db_path) {
    if (!db || !db_path || db_path[0] == '\0') return false;
    memset(db, 0, sizeof(*db));

    char parent[FM_MAX_PATH];
    if (fm_extract_parent_dir(db_path, parent, sizeof(parent))) {
        fm_platform_mkdir_p(parent);
    }

    int rc = sqlite3_open_v2(db_path, &db->conn,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
    if (rc != SQLITE_OK) {
        FM_LOGE("DB", "Failed to open SQLite DB %s: %s",
                db_path, db->conn ? sqlite3_errmsg(db->conn) : "oom");
        if (db->conn) {
            sqlite3_close(db->conn);
            db->conn = NULL;
        }
        return false;
    }

    fm_strlcpy(db->db_path, db_path, sizeof(db->db_path));
    fm_strlcpy(db->trash_dir, ".filemind_trash", sizeof(db->trash_dir));

    sqlite3_busy_timeout(db->conn, 5000);
    sqlite3_exec(db->conn, "PRAGMA foreign_keys = ON;", NULL, NULL, NULL);
    sqlite3_exec(db->conn, "PRAGMA journal_mode = WAL;", NULL, NULL, NULL);

    FM_LOGI("DB", "Opened database: %s", db_path);
    return true;
}

void fm_db_close(FmDatabase *db) {
    if (!db) return;
    if (db->conn) {
        sqlite3_close(db->conn);
        db->conn = NULL;
    }
}

bool fm_db_init_schema(FmDatabase *db, const char *schema_sql_path) {
    if (!db || !db->conn || !schema_sql_path) return false;

    FILE *fp = fopen(schema_sql_path, "rb");
    if (!fp) {
        FM_LOGE("DB", "Cannot open schema file: %s", schema_sql_path);
        return false;
    }

    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0 || sz > 1024L * 1024L) {
        fclose(fp);
        FM_LOGE("DB", "Invalid schema file size: %ld", sz);
        return false;
    }

    char *sql = (char *)fm_malloc((size_t)sz + 1);
    if (!sql) {
        fclose(fp);
        return false;
    }
    size_t rd = fread(sql, 1, (size_t)sz, fp);
    fclose(fp);
    sql[rd] = '\0';

    char *errmsg = NULL;
    int rc = sqlite3_exec(db->conn, sql, NULL, NULL, &errmsg);
    fm_free((void **)&sql);

    if (rc != SQLITE_OK) {
        FM_LOGE("DB", "Schema init error: %s", errmsg ? errmsg : "unknown");
        sqlite3_free(errmsg);
        return false;
    }

    FM_LOGI("DB", "Schema initialized from %s", schema_sql_path);
    return true;
}

bool fm_db_begin(FmDatabase *db) {
    if (!db || !db->conn) return false;
    return sqlite3_exec(db->conn, "BEGIN IMMEDIATE;", NULL, NULL, NULL) == SQLITE_OK;
}

bool fm_db_commit(FmDatabase *db) {
    if (!db || !db->conn) return false;
    return sqlite3_exec(db->conn, "COMMIT;", NULL, NULL, NULL) == SQLITE_OK;
}

bool fm_db_rollback(FmDatabase *db) {
    if (!db || !db->conn) return false;
    return sqlite3_exec(db->conn, "ROLLBACK;", NULL, NULL, NULL) == SQLITE_OK;
}

bool fm_db_add_approved_root(FmDatabase *db, const char *root_path, const char *label) {
    if (!db || !db->conn || !root_path || fm_has_path_traversal(root_path)) return false;

    char canonical[FM_MAX_PATH];
    if (!fm_platform_canonicalize_path(root_path, canonical, sizeof(canonical))) {
        return false;
    }
    if (!fm_platform_dir_exists(canonical)) {
        FM_LOGW("SEC", "Approved root does not exist or is not a directory: %s", canonical);
        return false;
    }

    const char *sql =
        "INSERT INTO approved_roots (root_path, label, created_at) "
        "VALUES (?, ?, ?) "
        "ON CONFLICT(root_path) DO UPDATE SET label = excluded.label;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_text(stmt, 1, canonical, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, label ? label : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 3, fm_platform_now_sec());

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_db_list_approved_roots(FmDatabase *db, char ***out_roots, size_t *out_count) {
    if (!db || !db->conn || !out_roots || !out_count) return false;
    *out_roots = NULL;
    *out_count = 0;

    const char *sql = "SELECT root_path FROM approved_roots ORDER BY id ASC;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }

    size_t cap = 4;
    char **roots = (char **)fm_calloc(cap, sizeof(char *));
    if (!roots) {
        sqlite3_finalize(stmt);
        return false;
    }

    size_t count = 0;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *rp = (const char *)sqlite3_column_text(stmt, 0);
        if (!rp) continue;
        if (count == cap) {
            cap *= 2;
            char **nr = (char **)fm_realloc(roots, cap * sizeof(char *));
            if (!nr) {
                fm_db_free_roots(roots, count);
                sqlite3_finalize(stmt);
                return false;
            }
            roots = nr;
        }
        roots[count++] = fm_strdup(rp);
    }
    sqlite3_finalize(stmt);

    *out_roots = roots;
    *out_count = count;
    return true;
}

void fm_db_free_roots(char **roots, size_t count) {
    if (!roots) return;
    for (size_t i = 0; i < count; i++) {
        fm_free((void **)&roots[i]);
    }
    fm_free((void **)&roots);
}

bool fm_db_is_path_approved(FmDatabase *db, const char *path) {
    if (!db || !db->conn || !path || fm_has_path_traversal(path)) return false;

    char canonical[FM_MAX_PATH];
    if (!fm_platform_canonicalize_path(path, canonical, sizeof(canonical))) {
        return false;
    }

    char **roots = NULL;
    size_t count = 0;
    if (!fm_db_list_approved_roots(db, &roots, &count)) {
        return false;
    }

    bool allowed = false;
    for (size_t i = 0; i < count; i++) {
        if (fm_is_subpath(roots[i], canonical)) {
            allowed = true;
            break;
        }
    }
    fm_db_free_roots(roots, count);
    return allowed;
}

void fm_db_set_trash_dir(FmDatabase *db, const char *trash_dir) {
    if (!db || !trash_dir) return;
    fm_strlcpy(db->trash_dir, trash_dir, sizeof(db->trash_dir));
    fm_platform_mkdir_p(db->trash_dir);
}
