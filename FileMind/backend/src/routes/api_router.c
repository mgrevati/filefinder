#include "api.h"
#include "json_utils.h"
#include "platform.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool fm_app_init(FmAppContext *app, const char *db_path, const char *schema_path,
                 const char *trash_dir, int port) {
    if (!app) return false;
    memset(app, 0, sizeof(*app));
    app->port = port > 0 ? port : 8080;

    if (!fm_db_open(&app->db, db_path ? db_path : "database/filemind.db")) {
        return false;
    }
    if (!fm_db_init_schema(&app->db, schema_path ? schema_path : "database/schema.sql")) {
        fm_db_close(&app->db);
        return false;
    }
    if (trash_dir && trash_dir[0]) {
        fm_db_set_trash_dir(&app->db, trash_dir);
    }

    fm_ops_init(&app->op_manager);
    fm_dlist_init(&app->recent_lru, 50);
    fm_search_index_init(&app->search_index);
    fm_search_index_rebuild(&app->search_index, &app->db);
    return true;
}

void fm_app_destroy(FmAppContext *app) {
    if (!app) return;
    fm_search_index_destroy(&app->search_index);
    fm_dlist_destroy(&app->recent_lru, free);
    fm_ops_destroy(&app->op_manager);
    fm_db_close(&app->db);
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_decode(const char *src, char *dst, size_t dst_size) {
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 1 < dst_size; i++) {
        if (src[i] == '+') {
            dst[j++] = ' ';
        } else if (src[i] == '%' && isxdigit((unsigned char)src[i + 1]) && isxdigit((unsigned char)src[i + 2])) {
            int hi = hex_val(src[i + 1]);
            int lo = hex_val(src[i + 2]);
            dst[j++] = (char)((hi << 4) | lo);
            i += 2;
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}

bool fm_api_get_query_param(const char *query_string, const char *key,
                            char *out_val, size_t out_size) {
    if (!query_string || !key || !out_val || out_size == 0) return false;
    out_val[0] = '\0';
    size_t klen = strlen(key);
    const char *p = query_string;
    if (*p == '?') p++;

    while (*p) {
        const char *amp = strchr(p, '&');
        size_t pair_len = amp ? (size_t)(amp - p) : strlen(p);
        const char *eq = memchr(p, '=', pair_len);
        if (eq) {
            size_t cur_klen = (size_t)(eq - p);
            if (cur_klen == klen && strncmp(p, key, klen) == 0) {
                size_t vlen = pair_len - cur_klen - 1;
                char raw[1024];
                if (vlen >= sizeof(raw)) vlen = sizeof(raw) - 1;
                memcpy(raw, eq + 1, vlen);
                raw[vlen] = '\0';
                url_decode(raw, out_val, out_size);
                return true;
            }
        }
        if (!amp) break;
        p = amp + 1;
    }
    return false;
}

static bool parse_id_after(const char *path, const char *prefix, int64_t *out_id, const char **out_rest) {
    size_t plen = strlen(prefix);
    if (strncmp(path, prefix, plen) != 0) return false;
    const char *num = path + plen;
    if (!isdigit((unsigned char)*num)) return false;
    char *end = NULL;
    long long id = strtoll(num, &end, 10);
    if (end == num || id <= 0) return false;
    if (*end != '\0' && *end != '/') return false;
    *out_id = (int64_t)id;
    if (out_rest) *out_rest = end;
    return true;
}

FmApiResponse fm_api_dispatch(FmAppContext *app, const char *method,
                              const char *path, const char *query_string,
                              const char *body) {
    FmApiResponse res = {404, NULL};
    if (!app || !method || !path) {
        res.status_code = 400;
        res.json_body = fm_json_err("Bad request", "Missing method or path");
        return res;
    }

    const char *q = query_string ? query_string : "";
    const char *b = body ? body : "";

    /* CORS Preflight */
    if (strcmp(method, "OPTIONS") == 0) {
        res.status_code = 204;
        res.json_body = fm_strdup("");
        return res;
    }

    /* Health & Roots */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/health") == 0) {
        return fm_ctrl_health(app);
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/roots") == 0) {
        return fm_ctrl_list_roots(app);
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/roots") == 0) {
        return fm_ctrl_add_root(app, b);
    }

    /* Scanner */
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/scan") == 0) {
        return fm_ctrl_scan_start(app, b);
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/scan/status") == 0) {
        return fm_ctrl_scan_status(app);
    }

    /* Search & Autocomplete */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/search") == 0) {
        return fm_ctrl_search(app, q);
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/search/suggestions") == 0) {
        return fm_ctrl_search_suggestions(app, q);
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/content/search") == 0) {
        return fm_ctrl_content_search(app, q);
    }

    /* Priority & Missing special routes (must precede /api/files/:id) */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/files/priority") == 0) {
        return fm_ctrl_list_priority(app, q);
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/files/missing") == 0) {
        return fm_ctrl_missing_files(app, q);
    }

    /* Files collection & single file */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/files") == 0) {
        return fm_ctrl_list_files(app, q);
    }

    int64_t id = 0;
    const char *rest = NULL;
    if (parse_id_after(path, "/api/files/", &id, &rest)) {
        if (*rest == '\0') {
            if (strcmp(method, "GET") == 0)    return fm_ctrl_get_file(app, id);
            if (strcmp(method, "DELETE") == 0) return fm_ctrl_trash_file(app, id, b);
        } else if (strcmp(rest, "/related") == 0 && strcmp(method, "GET") == 0) {
            return fm_ctrl_related_files(app, id, q);
        } else if (strcmp(rest, "/priority") == 0 && strcmp(method, "POST") == 0) {
            return fm_ctrl_set_priority(app, id, b);
        }
    }

    /* Duplicates, Categories, Storage Dashboard */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/duplicates") == 0) {
        return fm_ctrl_duplicates(app);
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/categories") == 0) {
        return fm_ctrl_categories(app);
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/storage/dashboard") == 0) {
        return fm_ctrl_storage_dashboard(app, q);
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/storage/largest") == 0) {
        return fm_ctrl_storage_largest(app, q);
    }

    /* Lost Context Recovery */
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/recovery/context") == 0) {
        return fm_ctrl_lost_context(app, b);
    }

    /* File Time Machine History */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/history") == 0) {
        return fm_ctrl_history_all(app, q);
    }
    if (strcmp(method, "GET") == 0 && parse_id_after(path, "/api/history/", &id, &rest) && *rest == '\0') {
        return fm_ctrl_history_file(app, id, q);
    }

    /* Smart Folder Organiser */
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/organiser/preview") == 0) {
        return fm_ctrl_organiser_preview(app, b);
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/organiser/execute") == 0) {
        return fm_ctrl_organiser_execute(app, b);
    }

    /* Undo / Redo */
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/operations/undo") == 0) {
        return fm_ctrl_undo(app);
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/operations/redo") == 0) {
        return fm_ctrl_redo(app);
    }

    /* Smart Recycle Bin */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/recycle-bin") == 0) {
        return fm_ctrl_recycle_list(app);
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/recycle-bin/restore") == 0) {
        return fm_ctrl_recycle_restore(app, b);
    }
    if (strcmp(method, "DELETE") == 0 && parse_id_after(path, "/api/recycle-bin/", &id, &rest) && *rest == '\0') {
        return fm_ctrl_recycle_purge(app, id, q, b);
    }

    /* Project Bundles */
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/project-bundles/auto-generate") == 0) {
        return fm_ctrl_bundle_auto(app);
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/project-bundles") == 0) {
        return fm_ctrl_bundle_create(app, b);
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/project-bundles") == 0) {
        return fm_ctrl_bundle_list(app);
    }
    if (parse_id_after(path, "/api/project-bundles/", &id, &rest)) {
        if (*rest == '\0' && strcmp(method, "GET") == 0) {
            return fm_ctrl_bundle_get(app, id);
        }
        if (strcmp(rest, "/files") == 0 && strcmp(method, "POST") == 0) {
            return fm_ctrl_bundle_add_file(app, id, b);
        }
        int64_t fid = 0;
        const char *frest = NULL;
        if (strcmp(method, "DELETE") == 0 && parse_id_after(rest, "/files/", &fid, &frest) && *frest == '\0') {
            return fm_ctrl_bundle_remove_file(app, id, fid);
        }
    }

    /* Smart Storage Cleanup Simulator */
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/cleanup/preview") == 0) {
        return fm_ctrl_cleanup_preview(app, b);
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/cleanup/execute") == 0) {
        return fm_ctrl_cleanup_execute(app, b);
    }

    res.status_code = 404;
    res.json_body = fm_json_err("Endpoint not found", path);
    return res;
}
