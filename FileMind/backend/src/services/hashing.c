#include "hashing.h"
#include "json_utils.h"
#include "platform.h"
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HASH_BUF_SIZE 65536

bool fm_hash_file_sha256(const char *path, char out_hex[65]) {
    if (!path || !out_hex) return false;
    out_hex[0] = '\0';

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        FM_LOGW("HASH", "Cannot open file for hashing: %s", path);
        return false;
    }

    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) {
        fclose(fp);
        return false;
    }

    if (EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) != 1) {
        EVP_MD_CTX_free(ctx);
        fclose(fp);
        return false;
    }

    unsigned char *buf = (unsigned char *)fm_malloc(HASH_BUF_SIZE);
    if (!buf) {
        EVP_MD_CTX_free(ctx);
        fclose(fp);
        return false;
    }

    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, HASH_BUF_SIZE, fp)) > 0) {
        if (EVP_DigestUpdate(ctx, buf, n) != 1) {
            ok = false;
            break;
        }
    }
    if (ferror(fp)) ok = false;

    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int dlen = 0;
    if (ok && EVP_DigestFinal_ex(ctx, digest, &dlen) == 1 && dlen == 32) {
        static const char hex[] = "0123456789abcdef";
        for (unsigned int i = 0; i < dlen; i++) {
            out_hex[i * 2]     = hex[(digest[i] >> 4) & 0xF];
            out_hex[i * 2 + 1] = hex[digest[i] & 0xF];
        }
        out_hex[64] = '\0';
    } else {
        ok = false;
    }

    fm_free((void **)&buf);
    EVP_MD_CTX_free(ctx);
    fclose(fp);
    return ok;
}

int64_t fm_hash_compute_missing(FmDatabase *db) {
    if (!db || !db->conn) return 0;

    const char *sql =
        "SELECT f.id, f.path FROM files f "
        "LEFT JOIN file_hashes h ON f.id = h.file_id "
        "WHERE f.status = 'ACTIVE' AND (h.id IS NULL OR h.hashed_at < f.modified_at);";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return 0;

    typedef struct { int64_t id; char path[FM_MAX_PATH]; } HashTarget;
    size_t cap = 32, cnt = 0;
    HashTarget *targets = (HashTarget *)fm_calloc(cap, sizeof(HashTarget));
    if (!targets) { sqlite3_finalize(stmt); return 0; }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        if (cnt == cap) {
            cap *= 2;
            HashTarget *nt = (HashTarget *)fm_realloc(targets, cap * sizeof(HashTarget));
            if (!nt) break;
            targets = nt;
        }
        targets[cnt].id = sqlite3_column_int64(stmt, 0);
        const char *p = (const char *)sqlite3_column_text(stmt, 1);
        fm_strlcpy(targets[cnt].path, p ? p : "", FM_MAX_PATH);
        cnt++;
    }
    sqlite3_finalize(stmt);

    int64_t hashed = 0;
    for (size_t i = 0; i < cnt; i++) {
        char hex[65];
        if (fm_hash_file_sha256(targets[i].path, hex)) {
            if (fm_model_upsert_hash(db, targets[i].id, hex)) {
                hashed++;
            }
        }
    }
    fm_free((void **)&targets);
    return hashed;
}

bool fm_duplicates_find(FmDatabase *db, FmDuplicateReport *out_report) {
    if (!db || !db->conn || !out_report) return false;
    memset(out_report, 0, sizeof(*out_report));

    const char *grp_sql =
        "SELECT h.sha256_hash, f.size_bytes, COUNT(*) AS cnt "
        "FROM file_hashes h "
        "JOIN files f ON f.id = h.file_id "
        "WHERE f.status = 'ACTIVE' "
        "GROUP BY h.sha256_hash "
        "HAVING cnt > 1 "
        "ORDER BY (f.size_bytes * (cnt - 1)) DESC;";

    sqlite3_stmt *gstmt = NULL;
    if (sqlite3_prepare_v2(db->conn, grp_sql, -1, &gstmt, NULL) != SQLITE_OK) return false;

    size_t cap = 8;
    out_report->groups = (FmDuplicateGroup *)fm_calloc(cap, sizeof(FmDuplicateGroup));
    if (!out_report->groups) {
        sqlite3_finalize(gstmt);
        return false;
    }

    while (sqlite3_step(gstmt) == SQLITE_ROW) {
        if (out_report->group_count == cap) {
            cap *= 2;
            FmDuplicateGroup *ng = (FmDuplicateGroup *)fm_realloc(
                out_report->groups, cap * sizeof(FmDuplicateGroup));
            if (!ng) break;
            out_report->groups = ng;
        }
        FmDuplicateGroup *grp = &out_report->groups[out_report->group_count];
        memset(grp, 0, sizeof(*grp));
        const char *hash = (const char *)sqlite3_column_text(gstmt, 0);
        fm_strlcpy(grp->sha256_hash, hash ? hash : "", sizeof(grp->sha256_hash));
        grp->file_size = sqlite3_column_int64(gstmt, 1);
        int64_t cnt = sqlite3_column_int64(gstmt, 2);
        grp->potential_savings = grp->file_size * (cnt - 1);
        fm_file_list_init(&grp->files);

        const char *f_sql =
            "SELECT f.id, f.file_uid, f.filename, f.extension, f.path, f.parent_dir, "
            "f.size_bytes, f.category_id, COALESCE(c.name, 'Other Files'), f.created_at, "
            "f.modified_at, f.accessed_at, f.indexed_at, f.last_verified_at, "
            "f.access_count, f.is_symlink, f.status, h.sha256_hash "
            "FROM files f "
            "JOIN file_hashes h ON f.id = h.file_id "
            "LEFT JOIN file_categories c ON f.category_id = c.id "
            "WHERE f.status = 'ACTIVE' AND h.sha256_hash = ? "
            "ORDER BY f.indexed_at ASC, f.id ASC;";

        sqlite3_stmt *fstmt = NULL;
        if (sqlite3_prepare_v2(db->conn, f_sql, -1, &fstmt, NULL) == SQLITE_OK) {
            sqlite3_bind_text(fstmt, 1, grp->sha256_hash, -1, SQLITE_TRANSIENT);
            while (sqlite3_step(fstmt) == SQLITE_ROW) {
                FmFileRecord rec;
                memset(&rec, 0, sizeof(rec));
                rec.id = sqlite3_column_int64(fstmt, 0);
                fm_strlcpy(rec.file_uid, (const char *)sqlite3_column_text(fstmt, 1), sizeof(rec.file_uid));
                fm_strlcpy(rec.filename, (const char *)sqlite3_column_text(fstmt, 2), sizeof(rec.filename));
                fm_strlcpy(rec.extension, (const char *)sqlite3_column_text(fstmt, 3), sizeof(rec.extension));
                fm_strlcpy(rec.path, (const char *)sqlite3_column_text(fstmt, 4), sizeof(rec.path));
                fm_strlcpy(rec.parent_dir, (const char *)sqlite3_column_text(fstmt, 5), sizeof(rec.parent_dir));
                rec.size_bytes = sqlite3_column_int64(fstmt, 6);
                rec.category_id = sqlite3_column_int(fstmt, 7);
                fm_strlcpy(rec.category_name, (const char *)sqlite3_column_text(fstmt, 8), sizeof(rec.category_name));
                rec.created_at = sqlite3_column_int64(fstmt, 9);
                rec.modified_at = sqlite3_column_int64(fstmt, 10);
                rec.accessed_at = sqlite3_column_int64(fstmt, 11);
                rec.indexed_at = sqlite3_column_int64(fstmt, 12);
                rec.last_verified_at = sqlite3_column_int64(fstmt, 13);
                rec.access_count = sqlite3_column_int64(fstmt, 14);
                rec.is_symlink = sqlite3_column_int(fstmt, 15) != 0;
                fm_strlcpy(rec.status, (const char *)sqlite3_column_text(fstmt, 16), sizeof(rec.status));
                fm_strlcpy(rec.sha256_hash, (const char *)sqlite3_column_text(fstmt, 17), sizeof(rec.sha256_hash));
                fm_file_list_push(&grp->files, &rec);
            }
            sqlite3_finalize(fstmt);
        }

        out_report->total_duplicate_files += (cnt - 1);
        out_report->total_potential_savings += grp->potential_savings;
        out_report->group_count++;
    }
    sqlite3_finalize(gstmt);
    return true;
}

void fm_duplicates_free(FmDuplicateReport *report) {
    if (!report) return;
    for (size_t i = 0; i < report->group_count; i++) {
        fm_file_list_free(&report->groups[i].files);
    }
    fm_free((void **)&report->groups);
    report->group_count = 0;
    report->total_duplicate_files = 0;
    report->total_potential_savings = 0;
}

bool fm_duplicates_to_json(const FmDuplicateReport *report, FmStrBuf *sb) {
    if (!report || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "group_count", (int64_t)report->group_count, true);
    fm_json_kv_i64(sb, "total_duplicate_files", report->total_duplicate_files, true);
    fm_json_kv_i64(sb, "total_potential_savings_bytes", report->total_potential_savings, true);
    fm_strbuf_append(sb, "\"groups\":[");
    for (size_t i = 0; i < report->group_count; i++) {
        const FmDuplicateGroup *g = &report->groups[i];
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_strbuf_append_char(sb, '{');
        fm_json_kv_str(sb, "sha256_hash", g->sha256_hash, true);
        fm_json_kv_i64(sb, "file_size", g->file_size, true);
        fm_json_kv_i64(sb, "potential_savings_bytes", g->potential_savings, true);
        fm_strbuf_append(sb, "\"files\":[");
        for (size_t j = 0; j < g->files.count; j++) {
            if (j > 0) fm_strbuf_append_char(sb, ',');
            fm_model_file_to_json(&g->files.items[j], sb);
        }
        fm_strbuf_append(sb, "]}");
    }
    fm_strbuf_append(sb, "]}");
    return true;
}
