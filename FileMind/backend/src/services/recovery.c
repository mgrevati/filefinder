#include "recovery.h"
#include "json_utils.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void fm_recovery_results_init(FmLostContextResults *res) {
    if (!res) return;
    res->items = NULL;
    res->count = 0;
    res->cap = 0;
}

void fm_recovery_results_free(FmLostContextResults *res) {
    if (!res) return;
    fm_free((void **)&res->items);
    res->count = 0;
    res->cap = 0;
}

static int cmp_hits_desc(const void *a, const void *b) {
    const FmLostContextHit *ha = (const FmLostContextHit *)a;
    const FmLostContextHit *hb = (const FmLostContextHit *)b;
    if (ha->relevance_score > hb->relevance_score) return -1;
    if (ha->relevance_score < hb->relevance_score) return 1;
    return 0;
}

static bool file_has_tag_or_content(FmDatabase *db, int64_t file_id, const char *term) {
    if (!term || term[0] == '\0') return false;
    char like_q[160];
    snprintf(like_q, sizeof(like_q), "%%%s%%", term);

    const char *sql =
        "SELECT 1 FROM file_tags WHERE file_id = ? AND tag LIKE ? COLLATE NOCASE "
        "UNION ALL "
        "SELECT 1 FROM extracted_content WHERE file_id = ? AND content_text LIKE ? COLLATE NOCASE "
        "LIMIT 1;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, file_id);
    sqlite3_bind_text(stmt, 2, like_q, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 3, file_id);
    sqlite3_bind_text(stmt, 4, like_q, -1, SQLITE_TRANSIENT);
    bool hit = (sqlite3_step(stmt) == SQLITE_ROW);
    sqlite3_finalize(stmt);
    return hit;
}

static bool file_in_topic_bundle(FmDatabase *db, int64_t file_id, const char *topic) {
    if (!topic || topic[0] == '\0') return false;
    char like_q[160];
    snprintf(like_q, sizeof(like_q), "%%%s%%", topic);
    const char *sql =
        "SELECT 1 FROM project_bundle_files pbf "
        "JOIN project_bundles pb ON pb.id = pbf.bundle_id "
        "WHERE pbf.file_id = ? AND (pb.name LIKE ? COLLATE NOCASE OR pb.topic_keywords LIKE ? COLLATE NOCASE) "
        "LIMIT 1;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, file_id);
    sqlite3_bind_text(stmt, 2, like_q, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, like_q, -1, SQLITE_TRANSIENT);
    bool hit = (sqlite3_step(stmt) == SQLITE_ROW);
    sqlite3_finalize(stmt);
    return hit;
}

bool fm_recovery_lost_context(FmDatabase *db, const FmLostContextQuery *query,
                              FmLostContextResults *out_res) {
    if (!db || !db->conn || !query || !out_res) return false;

    FmFileList candidates;
    fm_file_list_init(&candidates);
    if (!fm_model_list_files(db, "ALL", 0, 10000, 0, &candidates, NULL)) {
        fm_file_list_free(&candidates);
        return false;
    }

    double tol = query->size_tolerance_pct > 0.0 ? query->size_tolerance_pct : 0.5;
    int limit = query->limit > 0 ? query->limit : 25;

    for (size_t i = 0; i < candidates.count; i++) {
        const FmFileRecord *f = &candidates.items[i];
        if (strcmp(f->status, "TRASHED") == 0) continue;

        double score = 0.0;
        FmStrBuf reasons;
        fm_strbuf_init(&reasons, 128);

        /* 1. Approximate filename (Levenshtein + substring) */
        if (query->approx_filename[0]) {
            if (fm_strcasestr(f->filename, query->approx_filename) != NULL) {
                score += 35.0;
                fm_strbuf_append(&reasons, "filename-substring;");
            } else {
                size_t dist = fm_levenshtein(f->filename, query->approx_filename);
                size_t maxlen = strlen(f->filename);
                if (strlen(query->approx_filename) > maxlen) maxlen = strlen(query->approx_filename);
                if (maxlen > 0) {
                    double sim = 1.0 - ((double)dist / (double)maxlen);
                    if (sim >= 0.45) {
                        score += sim * 30.0;
                        fm_strbuf_append(&reasons, "fuzzy-filename;");
                    }
                }
            }
        }

        /* 2. Keywords in path, tags, or extracted content */
        if (query->keyword[0]) {
            if (fm_strcasestr(f->filename, query->keyword) != NULL ||
                fm_strcasestr(f->path, query->keyword) != NULL) {
                score += 20.0;
                fm_strbuf_append(&reasons, "keyword-path;");
            }
            if (file_has_tag_or_content(db, f->id, query->keyword)) {
                score += 25.0;
                fm_strbuf_append(&reasons, "keyword-tag/content;");
            }
        }

        /* 3. File type (category or extension) */
        if (query->file_type[0]) {
            if (fm_strcasecmp(f->category_name, query->file_type) == 0 ||
                fm_strcasecmp(f->extension, query->file_type) == 0) {
                score += 15.0;
                fm_strbuf_append(&reasons, "file-type;");
            }
        }

        /* 4. Approximate file size */
        if (query->approx_size_bytes >= 0) {
            double target = (double)(query->approx_size_bytes > 0 ? query->approx_size_bytes : 1);
            double diff = fabs((double)f->size_bytes - (double)query->approx_size_bytes);
            double ratio = diff / target;
            if (ratio <= tol) {
                score += (1.0 - (ratio / (tol + 0.01))) * 15.0;
                fm_strbuf_append(&reasons, "approx-size;");
            }
        }

        /* 5. Modification period */
        if (query->modified_from > 0 || query->modified_to > 0) {
            bool after_ok = (query->modified_from <= 0) || (f->modified_at >= query->modified_from);
            bool before_ok = (query->modified_to <= 0) || (f->modified_at <= query->modified_to);
            if (after_ok && before_ok) {
                score += 15.0;
                fm_strbuf_append(&reasons, "mod-period;");
            }
        }

        /* 6. Associated project or topic */
        if (query->topic[0]) {
            if (file_in_topic_bundle(db, f->id, query->topic) ||
                fm_strcasestr(f->path, query->topic) != NULL ||
                file_has_tag_or_content(db, f->id, query->topic)) {
                score += 20.0;
                fm_strbuf_append(&reasons, "project-topic;");
            }
        }

        if (score >= 10.0) {
            if (out_res->count == out_res->cap) {
                size_t ncap = out_res->cap == 0 ? 16 : out_res->cap * 2;
                FmLostContextHit *nh = (FmLostContextHit *)fm_realloc(
                    out_res->items, ncap * sizeof(FmLostContextHit));
                if (!nh) { fm_strbuf_free(&reasons); break; }
                out_res->items = nh;
                out_res->cap = ncap;
            }
            FmLostContextHit *hit = &out_res->items[out_res->count++];
            hit->file = *f;
            hit->relevance_score = score > 100.0 ? 100.0 : score;
            fm_strlcpy(hit->match_reasons, reasons.data ? reasons.data : "", sizeof(hit->match_reasons));
        }
        fm_strbuf_free(&reasons);
    }

    fm_file_list_free(&candidates);

    if (out_res->count > 1) {
        qsort(out_res->items, out_res->count, sizeof(FmLostContextHit), cmp_hits_desc);
    }
    if ((int)out_res->count > limit) {
        out_res->count = (size_t)limit;
    }
    return true;
}

bool fm_recovery_results_to_json(const FmLostContextResults *res, FmStrBuf *sb) {
    if (!res || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "total", (int64_t)res->count, true);
    fm_strbuf_append(sb, "\"matches\":[");
    for (size_t i = 0; i < res->count; i++) {
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_strbuf_append_char(sb, '{');
        fm_strbuf_append(sb, "\"file\":");
        fm_model_file_to_json(&res->items[i].file, sb);
        fm_strbuf_append_char(sb, ',');
        fm_json_kv_double(sb, "relevance_score", res->items[i].relevance_score, true);
        fm_json_kv_str(sb, "match_reasons", res->items[i].match_reasons, false);
        fm_strbuf_append_char(sb, '}');
    }
    fm_strbuf_append(sb, "]}");
    return true;
}
