#include "relationships.h"
#include "json_utils.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void fm_related_list_init(FmRelatedFileList *list) {
    if (!list) return;
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}

void fm_related_list_free(FmRelatedFileList *list) {
    if (!list) return;
    fm_free((void **)&list->items);
    list->count = 0;
    list->cap = 0;
}

static bool insert_edge_db(FmDatabase *db, int64_t src, int64_t dst,
                           const char *rtype, double weight, const char *reason) {
    if (src == dst) return false;
    int64_t a = src < dst ? src : dst;
    int64_t b = src < dst ? dst : src;
    const char *sql =
        "INSERT INTO file_relationships (source_file_id, target_file_id, relation_type, weight, reason, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(source_file_id, target_file_id, relation_type) "
        "DO UPDATE SET weight = excluded.weight, reason = excluded.reason, updated_at = excluded.updated_at;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, a);
    sqlite3_bind_int64(stmt, 2, b);
    sqlite3_bind_text(stmt, 3, rtype, -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 4, weight);
    sqlite3_bind_text(stmt, 5, reason ? reason : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 6, fm_platform_now_sec());
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

int64_t fm_relationships_rebuild(FmDatabase *db) {
    if (!db || !db->conn) return 0;
    int64_t edges_written = 0;

    fm_db_begin(db);
    sqlite3_exec(db->conn, "DELETE FROM file_relationships;", NULL, NULL, NULL);

    /* 1. Shared tags/keywords */
    const char *tag_sql =
        "SELECT t1.file_id, t2.file_id, COUNT(*) AS shared_cnt, GROUP_CONCAT(t1.tag, ', ') "
        "FROM file_tags t1 "
        "JOIN file_tags t2 ON t1.tag = t2.tag AND t1.file_id < t2.file_id "
        "JOIN files f1 ON f1.id = t1.file_id AND f1.status = 'ACTIVE' "
        "JOIN files f2 ON f2.id = t2.file_id AND f2.status = 'ACTIVE' "
        "GROUP BY t1.file_id, t2.file_id "
        "HAVING shared_cnt >= 1;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, tag_sql, -1, &stmt, NULL) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            int64_t f1 = sqlite3_column_int64(stmt, 0);
            int64_t f2 = sqlite3_column_int64(stmt, 1);
            int64_t sc = sqlite3_column_int64(stmt, 2);
            const char *tags = (const char *)sqlite3_column_text(stmt, 3);
            char reason[128];
            snprintf(reason, sizeof(reason), "Shared tags: %s", tags ? tags : "");
            if (insert_edge_db(db, f1, f2, "SHARED_KEYWORD", (double)sc * 1.5, reason)) {
                edges_written++;
            }
        }
        sqlite3_finalize(stmt);
    }

    /* 2. Same parent directory & same category */
    const char *cat_sql =
        "SELECT f1.id, f2.id, c.name "
        "FROM files f1 "
        "JOIN files f2 ON f1.category_id = f2.category_id AND f1.parent_dir = f2.parent_dir AND f1.id < f2.id "
        "LEFT JOIN file_categories c ON f1.category_id = c.id "
        "WHERE f1.status = 'ACTIVE' AND f2.status = 'ACTIVE' LIMIT 500;";
    if (sqlite3_prepare_v2(db->conn, cat_sql, -1, &stmt, NULL) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            int64_t f1 = sqlite3_column_int64(stmt, 0);
            int64_t f2 = sqlite3_column_int64(stmt, 1);
            const char *cn = (const char *)sqlite3_column_text(stmt, 2);
            char reason[128];
            snprintf(reason, sizeof(reason), "Same folder & category (%s)", cn ? cn : "Other");
            if (insert_edge_db(db, f1, f2, "SAME_CATEGORY", 1.0, reason)) {
                edges_written++;
            }
        }
        sqlite3_finalize(stmt);
    }

    /* 3. Same Project Bundle */
    const char *bnd_sql =
        "SELECT b1.file_id, b2.file_id, pb.name "
        "FROM project_bundle_files b1 "
        "JOIN project_bundle_files b2 ON b1.bundle_id = b2.bundle_id AND b1.file_id < b2.file_id "
        "JOIN project_bundles pb ON pb.id = b1.bundle_id;";
    if (sqlite3_prepare_v2(db->conn, bnd_sql, -1, &stmt, NULL) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            int64_t f1 = sqlite3_column_int64(stmt, 0);
            int64_t f2 = sqlite3_column_int64(stmt, 1);
            const char *bn = (const char *)sqlite3_column_text(stmt, 2);
            char reason[128];
            snprintf(reason, sizeof(reason), "Project bundle: %s", bn ? bn : "");
            if (insert_edge_db(db, f1, f2, "SAME_BUNDLE", 3.0, reason)) {
                edges_written++;
            }
        }
        sqlite3_finalize(stmt);
    }

    fm_db_commit(db);
    return edges_written;
}

typedef struct {
    FmDatabase        *db;
    FmRelatedFileList *out_list;
} RelVisitCtx;

static void on_graph_visit(const FmGraphVisitResult *res, void *ctx) {
    RelVisitCtx *vctx = (RelVisitCtx *)ctx;
    FmFileRecord rec;
    if (!fm_model_get_file_by_id(vctx->db, res->node_id, &rec)) return;
    if (strcmp(rec.status, "ACTIVE") != 0) return;

    if (vctx->out_list->count == vctx->out_list->cap) {
        size_t ncap = vctx->out_list->cap == 0 ? 16 : vctx->out_list->cap * 2;
        FmRelatedFileHit *nh = (FmRelatedFileHit *)fm_realloc(
            vctx->out_list->items, ncap * sizeof(FmRelatedFileHit));
        if (!nh) return;
        vctx->out_list->items = nh;
        vctx->out_list->cap = ncap;
    }

    FmRelatedFileHit *hit = &vctx->out_list->items[vctx->out_list->count++];
    hit->file = rec;
    hit->hop_distance = res->depth;
    hit->weight = res->edge_weight;
    fm_strlcpy(hit->relation_type, res->relation_type, sizeof(hit->relation_type));
    fm_strlcpy(hit->reason, res->reason, sizeof(hit->reason));
}

bool fm_relationships_discover(FmDatabase *db, int64_t file_id, int max_depth,
                               bool use_dfs, FmRelatedFileList *out_list) {
    if (!db || !db->conn || file_id <= 0 || !out_list) return false;
    if (max_depth <= 0) max_depth = 2;

    /* Ensure relationships exist if table empty */
    sqlite3_stmt *cstmt = NULL;
    int64_t rel_count = 0;
    if (sqlite3_prepare_v2(db->conn, "SELECT COUNT(*) FROM file_relationships;", -1, &cstmt, NULL) == SQLITE_OK) {
        if (sqlite3_step(cstmt) == SQLITE_ROW) rel_count = sqlite3_column_int64(cstmt, 0);
        sqlite3_finalize(cstmt);
    }
    if (rel_count == 0) {
        fm_relationships_rebuild(db);
    }

    FmGraph g;
    fm_graph_init(&g);
    fm_graph_add_node(&g, file_id);

    const char *sql =
        "SELECT source_file_id, target_file_id, weight, relation_type, reason "
        "FROM file_relationships;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            int64_t src = sqlite3_column_int64(stmt, 0);
            int64_t dst = sqlite3_column_int64(stmt, 1);
            double w    = sqlite3_column_double(stmt, 2);
            const char *rt  = (const char *)sqlite3_column_text(stmt, 3);
            const char *rsn = (const char *)sqlite3_column_text(stmt, 4);
            fm_graph_add_edge(&g, src, dst, w, rt, rsn, true);
        }
        sqlite3_finalize(stmt);
    }

    RelVisitCtx vctx = {db, out_list};
    if (use_dfs) {
        fm_graph_dfs(&g, file_id, max_depth, on_graph_visit, &vctx);
    } else {
        fm_graph_bfs(&g, file_id, max_depth, on_graph_visit, &vctx);
    }

    fm_graph_destroy(&g);
    return true;
}

bool fm_related_list_to_json(const FmRelatedFileList *list, const char *traversal, FmStrBuf *sb) {
    if (!list || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_str(sb, "traversal", traversal ? traversal : "BFS", true);
    fm_json_kv_i64(sb, "total", (int64_t)list->count, true);
    fm_strbuf_append(sb, "\"related_files\":[");
    for (size_t i = 0; i < list->count; i++) {
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_strbuf_append_char(sb, '{');
        fm_strbuf_append(sb, "\"file\":");
        fm_model_file_to_json(&list->items[i].file, sb);
        fm_strbuf_append_char(sb, ',');
        fm_json_kv_i64(sb, "hop_distance", list->items[i].hop_distance, true);
        fm_json_kv_double(sb, "weight", list->items[i].weight, true);
        fm_json_kv_str(sb, "relation_type", list->items[i].relation_type, true);
        fm_json_kv_str(sb, "reason", list->items[i].reason, false);
        fm_strbuf_append_char(sb, '}');
    }
    fm_strbuf_append(sb, "]}");
    return true;
}
