#include "api.h"
#include "content_search.h"
#include "hashing.h"
#include "history.h"
#include "json_utils.h"
#include "project_bundle.h"
#include "recovery.h"
#include "relationships.h"
#include "storage.h"
#include <stdlib.h>
#include <string.h>

static FmApiResponse make_res(int code, char *json) {
    FmApiResponse r = {code, json};
    return r;
}

FmApiResponse fm_ctrl_duplicates(FmAppContext *app) {
    FmDuplicateReport rep;
    if (!fm_duplicates_find(&app->db, &rep)) {
        return make_res(500, fm_json_err("Unable to detect duplicates", "Database query error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_duplicates_to_json(&rep, &sb);
    fm_duplicates_free(&rep);
    char *env = fm_json_ok("Duplicate analysis retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_categories(FmAppContext *app) {
    FmCategoryStat stats[8];
    size_t cnt = 0;
    if (!fm_storage_get_categories(&app->db, stats, &cnt)) {
        return make_res(500, fm_json_err("Unable to retrieve categories", "Database error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_strbuf_append(&sb, "{\"categories\":[");
    for (size_t i = 0; i < cnt; i++) {
        if (i > 0) fm_strbuf_append_char(&sb, ',');
        fm_strbuf_append_char(&sb, '{');
        fm_json_kv_i64(&sb, "category_id", stats[i].category_id, true);
        fm_json_kv_str(&sb, "name", stats[i].category_name, true);
        fm_json_kv_i64(&sb, "file_count", stats[i].file_count, true);
        fm_json_kv_i64(&sb, "total_bytes", stats[i].total_bytes, false);
        fm_strbuf_append_char(&sb, '}');
    }
    fm_strbuf_append(&sb, "]}");
    char *env = fm_json_ok("Categories retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_storage_dashboard(FmAppContext *app, const char *query) {
    char top_buf[16] = {0};
    fm_api_get_query_param(query, "top", top_buf, sizeof(top_buf));
    int top_n = top_buf[0] ? atoi(top_buf) : 10;

    FmStorageDashboard dash;
    fm_storage_dashboard_init(&dash);
    if (!fm_storage_get_dashboard(&app->db, top_n, &dash)) {
        fm_storage_dashboard_free(&dash);
        return make_res(500, fm_json_err("Unable to compute storage dashboard", "Database error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 1024);
    fm_storage_dashboard_to_json(&dash, &sb);
    fm_storage_dashboard_free(&dash);
    char *env = fm_json_ok("Storage intelligence dashboard retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_storage_largest(FmAppContext *app, const char *query) {
    char lim_buf[16] = {0};
    fm_api_get_query_param(query, "limit", lim_buf, sizeof(lim_buf));
    int limit = lim_buf[0] ? atoi(lim_buf) : 20;

    FmFileList list;
    fm_file_list_init(&list);
    if (!fm_storage_get_largest(&app->db, limit, &list)) {
        fm_file_list_free(&list);
        return make_res(500, fm_json_err("Unable to retrieve largest files", "Database error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_strbuf_append(&sb, "{\"files\":[");
    for (size_t i = 0; i < list.count; i++) {
        if (i > 0) fm_strbuf_append_char(&sb, ',');
        fm_model_file_to_json(&list.items[i], &sb);
    }
    fm_strbuf_append(&sb, "],");
    fm_json_kv_i64(&sb, "total", (int64_t)list.count, false);
    fm_strbuf_append_char(&sb, '}');
    fm_file_list_free(&list);

    char *env = fm_json_ok("Largest files retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_content_search(FmAppContext *app, const char *query) {
    char q[256] = {0}, lim_buf[16] = {0};
    fm_api_get_query_param(query, "q", q, sizeof(q));
    if (q[0] == '\0') fm_api_get_query_param(query, "keyword", q, sizeof(q));
    fm_api_get_query_param(query, "limit", lim_buf, sizeof(lim_buf));
    int limit = lim_buf[0] ? atoi(lim_buf) : 50;

    if (fm_str_is_empty(q)) {
        return make_res(400, fm_json_err("Missing content search query", "Provide query parameter ?q=..."));
    }

    FmContentSearchResults res;
    fm_content_results_init(&res);
    if (!fm_content_search(&app->db, q, limit, &res)) {
        fm_content_results_free(&res);
        return make_res(500, fm_json_err("Content search failed", "Database query error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_content_results_to_json(&res, &sb);
    fm_content_results_free(&res);
    char *env = fm_json_ok("Content search completed", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_related_files(FmAppContext *app, int64_t file_id, const char *query) {
    char depth_buf[16] = {0}, mode[16] = "BFS";
    fm_api_get_query_param(query, "depth", depth_buf, sizeof(depth_buf));
    fm_api_get_query_param(query, "mode", mode, sizeof(mode));
    int depth = depth_buf[0] ? atoi(depth_buf) : 2;
    bool use_dfs = (fm_strcasecmp(mode, "DFS") == 0);

    FmFileRecord rec;
    if (!fm_model_get_file_by_id(&app->db, file_id, &rec)) {
        return make_res(404, fm_json_err("File not found", "No indexed file with specified ID"));
    }

    FmRelatedFileList list;
    fm_related_list_init(&list);
    if (!fm_relationships_discover(&app->db, file_id, depth, use_dfs, &list)) {
        fm_related_list_free(&list);
        return make_res(500, fm_json_err("Related file discovery failed", "Graph traversal error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_related_list_to_json(&list, use_dfs ? "DFS" : "BFS", &sb);
    fm_related_list_free(&list);
    char *env = fm_json_ok("Related files discovered", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_lost_context(FmAppContext *app, const char *body) {
    FmJsonValue *json = fm_json_parse(body);
    if (!json) {
        return make_res(400, fm_json_err("Invalid JSON", "Expected context recovery criteria"));
    }
    FmLostContextQuery q;
    memset(&q, 0, sizeof(q));
    fm_strlcpy(q.approx_filename, fm_json_obj_get_str(json, "approx_filename", ""), sizeof(q.approx_filename));
    fm_strlcpy(q.keyword, fm_json_obj_get_str(json, "keyword", ""), sizeof(q.keyword));
    fm_strlcpy(q.file_type, fm_json_obj_get_str(json, "file_type", ""), sizeof(q.file_type));
    q.approx_size_bytes = fm_json_obj_get_i64(json, "approx_size_bytes", -1);
    q.size_tolerance_pct = fm_json_obj_get_double(json, "size_tolerance_pct", 0.5);
    q.modified_from = fm_json_obj_get_i64(json, "modified_from", 0);
    q.modified_to = fm_json_obj_get_i64(json, "modified_to", 0);
    fm_strlcpy(q.topic, fm_json_obj_get_str(json, "topic", ""), sizeof(q.topic));
    q.limit = (int)fm_json_obj_get_i64(json, "limit", 25);
    fm_json_free(json);

    FmLostContextResults res;
    fm_recovery_results_init(&res);
    if (!fm_recovery_lost_context(&app->db, &q, &res)) {
        fm_recovery_results_free(&res);
        return make_res(500, fm_json_err("Lost context search failed", "Scoring error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_recovery_results_to_json(&res, &sb);
    fm_recovery_results_free(&res);
    char *env = fm_json_ok("Lost context recovery matches retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_history_all(FmAppContext *app, const char *query) {
    char lim_buf[16] = {0}, off_buf[16] = {0};
    fm_api_get_query_param(query, "limit", lim_buf, sizeof(lim_buf));
    fm_api_get_query_param(query, "offset", off_buf, sizeof(off_buf));
    int limit = lim_buf[0] ? atoi(lim_buf) : 100;
    int offset = off_buf[0] ? atoi(off_buf) : 0;

    FmHistoryList list;
    fm_history_list_init(&list);
    if (!fm_history_get_all(&app->db, limit, offset, &list)) {
        fm_history_list_free(&list);
        return make_res(500, fm_json_err("Unable to retrieve history", "Database error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_history_list_to_json(&list, &sb);
    fm_history_list_free(&list);
    char *env = fm_json_ok("File Time Machine metadata history retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_history_file(FmAppContext *app, int64_t file_id, const char *query) {
    char lim_buf[16] = {0};
    fm_api_get_query_param(query, "limit", lim_buf, sizeof(lim_buf));
    int limit = lim_buf[0] ? atoi(lim_buf) : 100;

    FmHistoryList list;
    fm_history_list_init(&list);
    if (!fm_history_get_for_file(&app->db, file_id, limit, &list)) {
        fm_history_list_free(&list);
        return make_res(500, fm_json_err("Unable to retrieve file history", "Database error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_history_list_to_json(&list, &sb);
    fm_history_list_free(&list);
    char *env = fm_json_ok("File metadata timeline retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_bundle_create(FmAppContext *app, const char *body) {
    FmJsonValue *json = fm_json_parse(body);
    if (!json) {
        return make_res(400, fm_json_err("Invalid JSON", "Expected bundle name"));
    }
    const char *name = fm_json_obj_get_str(json, "name", "");
    const char *desc = fm_json_obj_get_str(json, "description", "");
    const char *topics = fm_json_obj_get_str(json, "topic_keywords", "");
    if (fm_str_is_empty(name)) {
        fm_json_free(json);
        return make_res(400, fm_json_err("Bundle name required", "Field 'name' cannot be empty"));
    }

    int64_t fids[256];
    size_t fcnt = 0;
    const FmJsonValue *arr = fm_json_obj_get(json, "file_ids");
    if (arr && arr->type == FM_JSON_ARRAY) {
        for (size_t i = 0; i < arr->u.arr.count && fcnt < 256; i++) {
            if (arr->u.arr.items[i]->type == FM_JSON_NUMBER) {
                fids[fcnt++] = (int64_t)arr->u.arr.items[i]->u.num_val;
            }
        }
    }

    int64_t bid = 0;
    bool ok = fm_bundle_create(&app->db, name, desc, topics, fids, fcnt, &bid);
    fm_json_free(json);
    if (!ok) {
        return make_res(400, fm_json_err("Unable to create project bundle", "Duplicate name or DB error"));
    }

    FmProjectBundle b;
    fm_bundle_get(&app->db, bid, &b);
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_bundle_to_json(&b, true, &sb);
    fm_bundle_free(&b);
    char *env = fm_json_ok("Project bundle created", sb.data);
    fm_strbuf_free(&sb);
    return make_res(201, env);
}

FmApiResponse fm_ctrl_bundle_list(FmAppContext *app) {
    FmProjectBundleList list;
    fm_bundle_list_init(&list);
    if (!fm_bundle_list(&app->db, &list)) {
        fm_bundle_list_free(&list);
        return make_res(500, fm_json_err("Unable to list project bundles", "Database error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_bundle_list_to_json(&list, &sb);
    fm_bundle_list_free(&list);
    char *env = fm_json_ok("Project bundles retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_bundle_get(FmAppContext *app, int64_t bundle_id) {
    FmProjectBundle b;
    if (!fm_bundle_get(&app->db, bundle_id, &b)) {
        fm_bundle_free(&b);
        return make_res(404, fm_json_err("Project bundle not found", "Invalid bundle ID"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_bundle_to_json(&b, true, &sb);
    fm_bundle_free(&b);
    char *env = fm_json_ok("Project bundle retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_bundle_add_file(FmAppContext *app, int64_t bundle_id, const char *body) {
    FmJsonValue *json = fm_json_parse(body);
    if (!json) return make_res(400, fm_json_err("Invalid JSON", "Expected file_id"));
    int64_t fid = fm_json_obj_get_i64(json, "file_id", 0);
    fm_json_free(json);
    if (fid <= 0 || !fm_bundle_add_file(&app->db, bundle_id, fid)) {
        return make_res(400, fm_json_err("Unable to add file to bundle", "Invalid bundle_id or file_id"));
    }
    return make_res(200, fm_json_ok("File added to virtual project bundle", "{}"));
}

FmApiResponse fm_ctrl_bundle_remove_file(FmAppContext *app, int64_t bundle_id, int64_t file_id) {
    if (!fm_bundle_remove_file(&app->db, bundle_id, file_id)) {
        return make_res(400, fm_json_err("Unable to remove file from bundle", "Database error"));
    }
    return make_res(200, fm_json_ok("File removed from virtual project bundle", "{}"));
}

FmApiResponse fm_ctrl_bundle_auto(FmAppContext *app) {
    int64_t cnt = fm_bundle_auto_generate(&app->db);
    FmStrBuf sb;
    fm_strbuf_init(&sb, 64);
    fm_strbuf_append_char(&sb, '{');
    fm_json_kv_i64(&sb, "bundles_generated", cnt, false);
    fm_strbuf_append_char(&sb, '}');
    char *env = fm_json_ok("Virtual project bundles auto-generated", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}
