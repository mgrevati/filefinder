#include "api.h"
#include "file_model.h"
#include "json_utils.h"
#include "missing.h"
#include "priority.h"
#include "recycle_bin.h"
#include "scanner.h"
#include "storage.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FmApiResponse make_res(int code, char *json) {
    FmApiResponse r = {code, json};
    return r;
}

FmApiResponse fm_ctrl_health(FmAppContext *app) {
    FmStrBuf sb;
    fm_strbuf_init(&sb, 128);
    fm_strbuf_append_char(&sb, '{');
    fm_json_kv_str(&sb, "service", "FileMind C Backend", true);
    fm_json_kv_str(&sb, "status", "UP", true);
    fm_json_kv_i64(&sb, "indexed_in_memory", (int64_t)app->search_index.id_tree.count, false);
    fm_strbuf_append_char(&sb, '}');
    char *env = fm_json_ok("FileMind backend is healthy", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_list_roots(FmAppContext *app) {
    char **roots = NULL;
    size_t count = 0;
    if (!fm_db_list_approved_roots(&app->db, &roots, &count)) {
        return make_res(500, fm_json_err("Failed to list approved roots", "Database query error"));
    }

    FmStrBuf sb;
    fm_strbuf_init(&sb, 256);
    fm_strbuf_append_char(&sb, '{');
    fm_json_kv_i64(&sb, "total", (int64_t)count, true);
    fm_strbuf_append(&sb, "\"roots\":[");
    for (size_t i = 0; i < count; i++) {
        if (i > 0) fm_strbuf_append_char(&sb, ',');
        fm_json_append_escaped(&sb, roots[i]);
    }
    fm_strbuf_append(&sb, "]}");
    fm_db_free_roots(roots, count);

    char *env = fm_json_ok("Approved roots retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_add_root(FmAppContext *app, const char *body) {
    FmJsonValue *json = fm_json_parse(body);
    if (!json) {
        return make_res(400, fm_json_err("Invalid JSON payload", "Expected JSON with root_path"));
    }
    const char *root_path = fm_json_obj_get_str(json, "root_path", "");
    const char *label = fm_json_obj_get_str(json, "label", "");
    if (fm_str_is_empty(root_path)) {
        fm_json_free(json);
        return make_res(400, fm_json_err("Missing root_path", "root_path is required"));
    }
    bool ok = fm_db_add_approved_root(&app->db, root_path, label);
    fm_json_free(json);
    if (!ok) {
        return make_res(400, fm_json_err("Unable to register approved root", "Directory invalid, non-existent, or unsafe"));
    }
    return make_res(201, fm_json_ok("Approved root registered", "{}"));
}

FmApiResponse fm_ctrl_scan_start(FmAppContext *app, const char *body) {
    FmJsonValue *json = fm_json_parse(body);
    if (!json) {
        return make_res(400, fm_json_err("Invalid JSON payload", "Expected JSON with path"));
    }
    const char *path = fm_json_obj_get_str(json, "path", "");
    bool approve = fm_json_obj_get_bool(json, "approve", false);
    bool compute_hashes = fm_json_obj_get_bool(json, "compute_hashes", true);
    bool extract_content = fm_json_obj_get_bool(json, "extract_content", true);

    if (fm_str_is_empty(path)) {
        fm_json_free(json);
        return make_res(400, fm_json_err("Missing scan path", "Field 'path' is required"));
    }

    if (approve) {
        fm_db_add_approved_root(&app->db, path, "User Scan Root");
    }

    FmScanStatus st;
    bool ok = fm_scanner_scan(&app->db, path, compute_hashes, extract_content, &st);
    fm_json_free(json);

    if (!ok) {
        return make_res(403, fm_json_err("Scan rejected or failed", st.error_message));
    }

    fm_search_index_rebuild(&app->search_index, &app->db);

    FmStrBuf sb;
    fm_strbuf_init(&sb, 256);
    fm_scanner_status_to_json(&st, &sb);
    char *env = fm_json_ok("Directory scan completed", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_scan_status(FmAppContext *app) {
    FmScanStatus st;
    if (!fm_scanner_get_status(&app->db, &st)) {
        return make_res(500, fm_json_err("Unable to retrieve scan status", "Database error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 256);
    fm_scanner_status_to_json(&st, &sb);
    char *env = fm_json_ok("Scan status retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_list_files(FmAppContext *app, const char *query) {
    char status[32] = "ACTIVE", cat_buf[64] = {0}, lim_buf[32] = {0}, off_buf[32] = {0};
    fm_api_get_query_param(query, "status", status, sizeof(status));
    fm_api_get_query_param(query, "category", cat_buf, sizeof(cat_buf));
    fm_api_get_query_param(query, "limit", lim_buf, sizeof(lim_buf));
    fm_api_get_query_param(query, "offset", off_buf, sizeof(off_buf));

    int cat_id = cat_buf[0] ? fm_model_category_id(cat_buf) : 0;
    int limit = lim_buf[0] ? atoi(lim_buf) : 100;
    int offset = off_buf[0] ? atoi(off_buf) : 0;

    FmFileList list;
    fm_file_list_init(&list);
    int64_t total = 0;
    if (!fm_model_list_files(&app->db, status, cat_id, limit, offset, &list, &total)) {
        fm_file_list_free(&list);
        return make_res(500, fm_json_err("Unable to retrieve files", "Database query failed"));
    }

    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_strbuf_append_char(&sb, '{');
    fm_strbuf_append(&sb, "\"files\":[");
    for (size_t i = 0; i < list.count; i++) {
        if (i > 0) fm_strbuf_append_char(&sb, ',');
        fm_model_file_to_json(&list.items[i], &sb);
    }
    fm_strbuf_append(&sb, "],");
    fm_json_kv_i64(&sb, "total", total, false);
    fm_strbuf_append_char(&sb, '}');

    fm_file_list_free(&list);
    char *env = fm_json_ok("Files retrieved successfully", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_get_file(FmAppContext *app, int64_t file_id) {
    FmFileRecord rec;
    if (!fm_model_get_file_by_id(&app->db, file_id, &rec)) {
        return make_res(404, fm_json_err("File not found", "No indexed file with the specified ID"));
    }
    fm_model_increment_access(&app->db, file_id);
    rec.access_count++;
    fm_storage_record_recent_access(&app->recent_lru, &rec);

    char **tags = NULL;
    size_t tag_cnt = 0;
    fm_model_get_tags(&app->db, file_id, &tags, &tag_cnt);

    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_strbuf_append(&sb, "{\"file\":");
    fm_model_file_to_json(&rec, &sb);
    fm_strbuf_append(&sb, ",\"tags\":[");
    for (size_t i = 0; i < tag_cnt; i++) {
        if (i > 0) fm_strbuf_append_char(&sb, ',');
        fm_json_append_escaped(&sb, tags[i]);
    }
    fm_strbuf_append(&sb, "]}");
    fm_model_free_tags(tags, tag_cnt);

    char *env = fm_json_ok("File metadata retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_trash_file(FmAppContext *app, int64_t file_id, const char *body) {
    char reason[128] = "Moved to Smart Recycle Bin via API";
    FmJsonValue *json = fm_json_parse(body);
    if (json) {
        const char *r = fm_json_obj_get_str(json, "reason", NULL);
        if (r && r[0]) fm_strlcpy(reason, r, sizeof(reason));
        fm_json_free(json);
    }

    int64_t bin_id = 0;
    char err[FM_MAX_ERR] = {0};
    if (!fm_recycle_move_to_bin(&app->db, &app->op_manager, file_id, reason, &bin_id, err, sizeof(err))) {
        return make_res(400, fm_json_err("Unable to move file to recycle bin", err));
    }
    fm_search_index_rebuild(&app->search_index, &app->db);

    FmStrBuf sb;
    fm_strbuf_init(&sb, 128);
    fm_strbuf_append_char(&sb, '{');
    fm_json_kv_i64(&sb, "bin_id", bin_id, true);
    fm_json_kv_i64(&sb, "file_id", file_id, false);
    fm_strbuf_append_char(&sb, '}');
    char *env = fm_json_ok("File moved to Smart Recycle Bin", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_search(FmAppContext *app, const char *query) {
    FmSearchFilter f;
    memset(&f, 0, sizeof(f));
    f.min_size = -1;
    f.max_size = -1;
    f.limit = 100;

    char buf[64];
    fm_api_get_query_param(query, "filename", f.filename, sizeof(f.filename));
    fm_api_get_query_param(query, "extension", f.extension, sizeof(f.extension));
    fm_api_get_query_param(query, "keyword", f.keyword, sizeof(f.keyword));
    if (f.keyword[0] == '\0') fm_api_get_query_param(query, "q", f.keyword, sizeof(f.keyword));
    fm_api_get_query_param(query, "category", f.category, sizeof(f.category));
    if (fm_api_get_query_param(query, "min_size", buf, sizeof(buf)) && buf[0]) f.min_size = strtoll(buf, NULL, 10);
    if (fm_api_get_query_param(query, "max_size", buf, sizeof(buf)) && buf[0]) f.max_size = strtoll(buf, NULL, 10);
    if (fm_api_get_query_param(query, "modified_after", buf, sizeof(buf)) && buf[0]) f.modified_after = strtoll(buf, NULL, 10);
    if (fm_api_get_query_param(query, "modified_before", buf, sizeof(buf)) && buf[0]) f.modified_before = strtoll(buf, NULL, 10);
    if (fm_api_get_query_param(query, "limit", buf, sizeof(buf)) && buf[0]) f.limit = atoi(buf);
    if (fm_api_get_query_param(query, "offset", buf, sizeof(buf)) && buf[0]) f.offset = atoi(buf);

    FmFileList list;
    fm_file_list_init(&list);
    int64_t total = 0;
    if (!fm_search_query(&app->db, &f, &list, &total)) {
        fm_file_list_free(&list);
        return make_res(500, fm_json_err("Search failed", "Database query error"));
    }

    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_strbuf_append_char(&sb, '{');
    fm_strbuf_append(&sb, "\"files\":[");
    for (size_t i = 0; i < list.count; i++) {
        if (i > 0) fm_strbuf_append_char(&sb, ',');
        fm_model_file_to_json(&list.items[i], &sb);
    }
    fm_strbuf_append(&sb, "],");
    fm_json_kv_i64(&sb, "total", total, false);
    fm_strbuf_append_char(&sb, '}');

    fm_file_list_free(&list);
    char *env = fm_json_ok("Search completed", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_search_suggestions(FmAppContext *app, const char *query) {
    char prefix[FM_MAX_NAME] = {0}, lim_buf[32] = {0};
    fm_api_get_query_param(query, "prefix", prefix, sizeof(prefix));
    if (prefix[0] == '\0') fm_api_get_query_param(query, "q", prefix, sizeof(prefix));
    fm_api_get_query_param(query, "limit", lim_buf, sizeof(lim_buf));
    size_t max_res = lim_buf[0] ? (size_t)atoi(lim_buf) : 10;
    if (max_res == 0 || max_res > 50) max_res = 10;

    char **names = (char **)fm_calloc(max_res, sizeof(char *));
    int64_t *ids = (int64_t *)fm_calloc(max_res, sizeof(int64_t));
    size_t found = fm_search_suggest(&app->search_index, prefix, names, ids, max_res);

    FmStrBuf sb;
    fm_strbuf_init(&sb, 256);
    fm_strbuf_append(&sb, "{\"suggestions\":[");
    for (size_t i = 0; i < found; i++) {
        if (i > 0) fm_strbuf_append_char(&sb, ',');
        fm_strbuf_append_char(&sb, '{');
        fm_json_kv_i64(&sb, "file_id", ids[i], true);
        fm_json_kv_str(&sb, "filename", names[i], false);
        fm_strbuf_append_char(&sb, '}');
        fm_free((void **)&names[i]);
    }
    fm_strbuf_append(&sb, "],");
    fm_json_kv_i64(&sb, "total", (int64_t)found, false);
    fm_strbuf_append_char(&sb, '}');

    fm_free((void **)&names);
    fm_free((void **)&ids);
    char *env = fm_json_ok("Autocomplete suggestions retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_set_priority(FmAppContext *app, int64_t file_id, const char *body) {
    FmJsonValue *json = fm_json_parse(body);
    if (!json) {
        return make_res(400, fm_json_err("Invalid JSON", "Expected priority_level (1-4) and optional note"));
    }
    int level = (int)fm_json_obj_get_i64(json, "priority_level", 2);
    const char *note = fm_json_obj_get_str(json, "note", "");
    bool ok = fm_priority_set(&app->db, file_id, level, note);
    fm_json_free(json);
    if (!ok) {
        return make_res(404, fm_json_err("Unable to set priority", "File not found or invalid priority"));
    }
    return make_res(200, fm_json_ok("File priority updated", "{}"));
}

FmApiResponse fm_ctrl_list_priority(FmAppContext *app, const char *query) {
    char min_buf[16] = {0};
    fm_api_get_query_param(query, "min_level", min_buf, sizeof(min_buf));
    int min_level = min_buf[0] ? atoi(min_buf) : 1;

    FmPriorityList list;
    fm_priority_list_init(&list);
    if (!fm_priority_list(&app->db, min_level, &list)) {
        fm_priority_list_free(&list);
        return make_res(500, fm_json_err("Unable to retrieve priority files", "Database error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_priority_list_to_json(&list, &sb);
    fm_priority_list_free(&list);
    char *env = fm_json_ok("Priority files retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_missing_files(FmAppContext *app, const char *query) {
    char refresh_buf[16] = {0};
    fm_api_get_query_param(query, "verify", refresh_buf, sizeof(refresh_buf));
    bool verify = (refresh_buf[0] == '\0' || strcmp(refresh_buf, "true") == 0 || strcmp(refresh_buf, "1") == 0);

    FmMissingReport rep;
    fm_missing_report_init(&rep);
    if (verify) {
        fm_missing_detect(&app->db, &rep);
    } else {
        fm_missing_list(&app->db, &rep.missing_files);
    }

    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_missing_report_to_json(&rep, &sb);
    fm_missing_report_free(&rep);
    char *env = fm_json_ok("Missing file verification completed", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}
