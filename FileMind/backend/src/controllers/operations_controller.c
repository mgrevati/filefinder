#include "api.h"
#include "cleanup.h"
#include "json_utils.h"
#include "operations.h"
#include "organiser.h"
#include "recycle_bin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FmApiResponse make_res(int code, char *json) {
    FmApiResponse r = {code, json};
    return r;
}

FmApiResponse fm_ctrl_organiser_preview(FmAppContext *app, const char *body) {
    FmJsonValue *json = fm_json_parse(body);
    if (!json) {
        return make_res(400, fm_json_err("Invalid JSON", "Expected target_root"));
    }
    const char *target_root = fm_json_obj_get_str(json, "target_root", "");
    const char *strategy = fm_json_obj_get_str(json, "strategy", "CATEGORY_DATE");

    FmOrganisePlan plan;
    char err[FM_MAX_ERR] = {0};
    bool ok = fm_organiser_preview(&app->db, target_root, strategy, &plan, err, sizeof(err));
    fm_json_free(json);
    if (!ok) {
        return make_res(400, fm_json_err("Unable to generate organiser preview", err));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_organise_plan_to_json(&plan, &sb);
    fm_organise_plan_free(&plan);
    char *env = fm_json_ok("Organisation preview generated (no files moved yet)", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_organiser_execute(FmAppContext *app, const char *body) {
    FmJsonValue *json = fm_json_parse(body);
    if (!json) {
        return make_res(400, fm_json_err("Invalid JSON", "Expected plan_uid and approved=true"));
    }
    const char *plan_uid = fm_json_obj_get_str(json, "plan_uid", "");
    bool approved = fm_json_obj_get_bool(json, "approved", false);

    int64_t moved = 0;
    char err[FM_MAX_ERR] = {0};
    bool ok = fm_organiser_execute(&app->db, &app->op_manager, plan_uid, approved,
                                   &moved, err, sizeof(err));
    fm_json_free(json);
    if (!ok) {
        return make_res(400, fm_json_err("Organisation execution failed", err));
    }
    fm_search_index_rebuild(&app->search_index, &app->db);

    FmStrBuf sb;
    fm_strbuf_init(&sb, 128);
    fm_strbuf_append_char(&sb, '{');
    fm_json_kv_str(&sb, "plan_uid", plan_uid, true);
    fm_json_kv_i64(&sb, "files_moved", moved, false);
    fm_strbuf_append_char(&sb, '}');
    char *env = fm_json_ok("Approved organisation plan executed", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_undo(FmAppContext *app) {
    FmFileOp op;
    char err[FM_MAX_ERR] = {0};
    if (!fm_ops_undo(&app->db, &app->op_manager, &op, err, sizeof(err))) {
        return make_res(400, fm_json_err("Undo failed", err));
    }
    fm_search_index_rebuild(&app->search_index, &app->db);

    FmStrBuf sb;
    fm_strbuf_init(&sb, 256);
    fm_ops_op_to_json(&op, &sb);
    char *env = fm_json_ok("Last operation undone", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_redo(FmAppContext *app) {
    FmFileOp op;
    char err[FM_MAX_ERR] = {0};
    if (!fm_ops_redo(&app->db, &app->op_manager, &op, err, sizeof(err))) {
        return make_res(400, fm_json_err("Redo failed", err));
    }
    fm_search_index_rebuild(&app->search_index, &app->db);

    FmStrBuf sb;
    fm_strbuf_init(&sb, 256);
    fm_ops_op_to_json(&op, &sb);
    char *env = fm_json_ok("Operation redone", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_recycle_list(FmAppContext *app) {
    FmRecycleList list;
    fm_recycle_list_init(&list);
    if (!fm_recycle_list(&app->db, &list)) {
        fm_recycle_list_free(&list);
        return make_res(500, fm_json_err("Unable to retrieve recycle bin", "Database error"));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_recycle_list_to_json(&list, &sb);
    fm_recycle_list_free(&list);
    char *env = fm_json_ok("Recycle bin contents retrieved", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_recycle_restore(FmAppContext *app, const char *body) {
    FmJsonValue *json = fm_json_parse(body);
    if (!json) {
        return make_res(400, fm_json_err("Invalid JSON", "Expected bin_id"));
    }
    int64_t bin_id = fm_json_obj_get_i64(json, "bin_id", 0);
    bool rename_on_conflict = fm_json_obj_get_bool(json, "rename_on_conflict", false);
    fm_json_free(json);

    bool conflict = false;
    char restored_path[FM_MAX_PATH] = {0};
    char err[FM_MAX_ERR] = {0};
    if (!fm_recycle_restore(&app->db, &app->op_manager, bin_id, rename_on_conflict,
                            &conflict, restored_path, sizeof(restored_path), err, sizeof(err))) {
        return make_res(conflict ? 409 : 400, fm_json_err("Unable to restore file", err));
    }
    fm_search_index_rebuild(&app->search_index, &app->db);

    FmStrBuf sb;
    fm_strbuf_init(&sb, 256);
    fm_strbuf_append_char(&sb, '{');
    fm_json_kv_i64(&sb, "bin_id", bin_id, true);
    fm_json_kv_str(&sb, "restored_path", restored_path, false);
    fm_strbuf_append_char(&sb, '}');
    char *env = fm_json_ok("File restored from Smart Recycle Bin", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_recycle_purge(FmAppContext *app, int64_t bin_id, const char *query, const char *body) {
    bool confirmed = false;
    char cbuf[16] = {0};
    if (fm_api_get_query_param(query, "confirm", cbuf, sizeof(cbuf))) {
        confirmed = (strcmp(cbuf, "true") == 0 || strcmp(cbuf, "1") == 0);
    }
    if (!confirmed && body && body[0]) {
        FmJsonValue *json = fm_json_parse(body);
        if (json) {
            confirmed = fm_json_obj_get_bool(json, "confirm", false);
            fm_json_free(json);
        }
    }

    char err[FM_MAX_ERR] = {0};
    if (!fm_recycle_purge(&app->db, bin_id, confirmed, err, sizeof(err))) {
        return make_res(400, fm_json_err("Permanent purge blocked or failed", err));
    }
    return make_res(200, fm_json_ok("File permanently deleted from Smart Recycle Bin", "{}"));
}

FmApiResponse fm_ctrl_cleanup_preview(FmAppContext *app, const char *body) {
    int64_t threshold = 10LL * 1024LL * 1024LL;
    if (body && body[0]) {
        FmJsonValue *json = fm_json_parse(body);
        if (json) {
            int64_t t = fm_json_obj_get_i64(json, "large_threshold_bytes", 0);
            if (t > 0) threshold = t;
            fm_json_free(json);
        }
    }

    FmCleanupPlan plan;
    char err[FM_MAX_ERR] = {0};
    if (!fm_cleanup_preview(&app->db, threshold, &plan, err, sizeof(err))) {
        return make_res(500, fm_json_err("Cleanup simulation failed", err));
    }
    FmStrBuf sb;
    fm_strbuf_init(&sb, 512);
    fm_cleanup_plan_to_json(&plan, &sb);
    fm_cleanup_plan_free(&plan);
    char *env = fm_json_ok("Storage cleanup preview generated (no files removed)", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}

FmApiResponse fm_ctrl_cleanup_execute(FmAppContext *app, const char *body) {
    FmJsonValue *json = fm_json_parse(body);
    if (!json) {
        return make_res(400, fm_json_err("Invalid JSON", "Expected plan_uid and approved=true"));
    }
    const char *plan_uid = fm_json_obj_get_str(json, "plan_uid", "");
    bool approved = fm_json_obj_get_bool(json, "approved", false);
    fm_json_free(json);

    int64_t trashed = 0, freed = 0;
    char err[FM_MAX_ERR] = {0};
    if (!fm_cleanup_execute(&app->db, &app->op_manager, plan_uid, approved,
                            &trashed, &freed, err, sizeof(err))) {
        return make_res(400, fm_json_err("Cleanup execution failed", err));
    }
    fm_search_index_rebuild(&app->search_index, &app->db);

    FmStrBuf sb;
    fm_strbuf_init(&sb, 128);
    fm_strbuf_append_char(&sb, '{');
    fm_json_kv_str(&sb, "plan_uid", plan_uid, true);
    fm_json_kv_i64(&sb, "files_moved_to_bin", trashed, true);
    fm_json_kv_i64(&sb, "reclaimed_bytes", freed, false);
    fm_strbuf_append_char(&sb, '}');
    char *env = fm_json_ok("Approved cleanup executed safely via Smart Recycle Bin", sb.data);
    fm_strbuf_free(&sb);
    return make_res(200, env);
}
