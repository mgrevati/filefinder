#ifndef FILEMIND_API_H
#define FILEMIND_API_H

#include "database.h"
#include "dsa_list.h"
#include "operations.h"
#include "search.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    FmDatabase    db;
    FmSearchIndex search_index;
    FmOpManager   op_manager;
    FmDList       recent_lru;
    int           port;
    bool          running;
} FmAppContext;

typedef struct {
    int   status_code;
    char *json_body; /* caller frees via fm_free */
} FmApiResponse;

/* App context lifecycle */
bool fm_app_init(FmAppContext *app, const char *db_path, const char *schema_path,
                 const char *trash_dir, int port);
void fm_app_destroy(FmAppContext *app);

/* Query parameter helper */
bool fm_api_get_query_param(const char *query_string, const char *key,
                            char *out_val, size_t out_size);

/* Pure HTTP-independent router dispatcher (also directly testable in unit tests) */
FmApiResponse fm_api_dispatch(FmAppContext *app, const char *method,
                              const char *path, const char *query_string,
                              const char *body);

/* Start / Stop libmicrohttpd REST server */
bool fm_api_server_run(FmAppContext *app);

/* Controller functions: File, Scan, Search, Priority, Missing */
FmApiResponse fm_ctrl_health(FmAppContext *app);
FmApiResponse fm_ctrl_list_roots(FmAppContext *app);
FmApiResponse fm_ctrl_add_root(FmAppContext *app, const char *body);
FmApiResponse fm_ctrl_scan_start(FmAppContext *app, const char *body);
FmApiResponse fm_ctrl_scan_status(FmAppContext *app);
FmApiResponse fm_ctrl_list_files(FmAppContext *app, const char *query);
FmApiResponse fm_ctrl_get_file(FmAppContext *app, int64_t file_id);
FmApiResponse fm_ctrl_trash_file(FmAppContext *app, int64_t file_id, const char *body);
FmApiResponse fm_ctrl_search(FmAppContext *app, const char *query);
FmApiResponse fm_ctrl_search_suggestions(FmAppContext *app, const char *query);
FmApiResponse fm_ctrl_set_priority(FmAppContext *app, int64_t file_id, const char *body);
FmApiResponse fm_ctrl_list_priority(FmAppContext *app, const char *query);
FmApiResponse fm_ctrl_missing_files(FmAppContext *app, const char *query);

/* Controller functions: Intelligence, Storage, Content, Graph, Recovery, History, Bundles */
FmApiResponse fm_ctrl_duplicates(FmAppContext *app);
FmApiResponse fm_ctrl_categories(FmAppContext *app);
FmApiResponse fm_ctrl_storage_dashboard(FmAppContext *app, const char *query);
FmApiResponse fm_ctrl_storage_largest(FmAppContext *app, const char *query);
FmApiResponse fm_ctrl_content_search(FmAppContext *app, const char *query);
FmApiResponse fm_ctrl_related_files(FmAppContext *app, int64_t file_id, const char *query);
FmApiResponse fm_ctrl_lost_context(FmAppContext *app, const char *body);
FmApiResponse fm_ctrl_history_all(FmAppContext *app, const char *query);
FmApiResponse fm_ctrl_history_file(FmAppContext *app, int64_t file_id, const char *query);
FmApiResponse fm_ctrl_bundle_create(FmAppContext *app, const char *body);
FmApiResponse fm_ctrl_bundle_list(FmAppContext *app);
FmApiResponse fm_ctrl_bundle_get(FmAppContext *app, int64_t bundle_id);
FmApiResponse fm_ctrl_bundle_add_file(FmAppContext *app, int64_t bundle_id, const char *body);
FmApiResponse fm_ctrl_bundle_remove_file(FmAppContext *app, int64_t bundle_id, int64_t file_id);
FmApiResponse fm_ctrl_bundle_auto(FmAppContext *app);

/* Controller functions: Organiser, Undo/Redo, Recycle Bin, Cleanup */
FmApiResponse fm_ctrl_organiser_preview(FmAppContext *app, const char *body);
FmApiResponse fm_ctrl_organiser_execute(FmAppContext *app, const char *body);
FmApiResponse fm_ctrl_undo(FmAppContext *app);
FmApiResponse fm_ctrl_redo(FmAppContext *app);
FmApiResponse fm_ctrl_recycle_list(FmAppContext *app);
FmApiResponse fm_ctrl_recycle_restore(FmAppContext *app, const char *body);
FmApiResponse fm_ctrl_recycle_purge(FmAppContext *app, int64_t bin_id, const char *query, const char *body);
FmApiResponse fm_ctrl_cleanup_preview(FmAppContext *app, const char *body);
FmApiResponse fm_ctrl_cleanup_execute(FmAppContext *app, const char *body);

#endif /* FILEMIND_API_H */
