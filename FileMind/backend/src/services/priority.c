#include "priority.h"
#include "dsa_heap.h"
#include "json_utils.h"
#include "platform.h"
#include <stdlib.h>
#include <string.h>

void fm_priority_list_init(FmPriorityList *list) {
    if (!list) return;
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}

void fm_priority_list_free(FmPriorityList *list) {
    if (!list) return;
    fm_free((void **)&list->items);
    list->count = 0;
    list->cap = 0;
}

bool fm_priority_set(FmDatabase *db, int64_t file_id, int priority_level, const char *note) {
    if (!db || !db->conn || file_id <= 0) return false;
    if (priority_level < 1) priority_level = 1;
    if (priority_level > 4) priority_level = 4;

    FmFileRecord rec;
    if (!fm_model_get_file_by_id(db, file_id, &rec)) return false;

    const char *sql =
        "INSERT INTO priority_files (file_id, priority_level, note, updated_at) "
        "VALUES (?, ?, ?, ?) "
        "ON CONFLICT(file_id) DO UPDATE SET priority_level = excluded.priority_level, "
        "note = excluded.note, updated_at = excluded.updated_at;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, file_id);
    sqlite3_bind_int(stmt, 2, priority_level);
    sqlite3_bind_text(stmt, 3, note ? note : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 4, fm_platform_now_sec());
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_priority_remove(FmDatabase *db, int64_t file_id) {
    if (!db || !db->conn || file_id <= 0) return false;
    const char *sql = "DELETE FROM priority_files WHERE file_id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int64(stmt, 1, file_id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool fm_priority_list(FmDatabase *db, int min_level, FmPriorityList *out_list) {
    if (!db || !db->conn || !out_list) return false;
    if (min_level < 1) min_level = 1;

    const char *sql =
        "SELECT f.id, pf.priority_level, pf.note, pf.updated_at "
        "FROM priority_files pf "
        "JOIN files f ON pf.file_id = f.id "
        "WHERE f.status = 'ACTIVE' AND pf.priority_level >= ?;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_int(stmt, 1, min_level);

    /* Order priority files using a Max-Heap keyed by (priority_level * 1000000 + access_count) */
    FmHeap heap;
    if (!fm_heap_init(&heap, 16, true)) {
        sqlite3_finalize(stmt);
        return false;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        int64_t fid = sqlite3_column_int64(stmt, 0);
        int level = sqlite3_column_int(stmt, 1);
        const char *note = (const char *)sqlite3_column_text(stmt, 2);
        int64_t upd = sqlite3_column_int64(stmt, 3);

        FmPriorityEntry *entry = (FmPriorityEntry *)fm_calloc(1, sizeof(FmPriorityEntry));
        if (!entry) continue;
        if (!fm_model_get_file_by_id(db, fid, &entry->file)) {
            fm_free((void **)&entry);
            continue;
        }
        entry->priority_level = level;
        fm_strlcpy(entry->note, note ? note : "", sizeof(entry->note));
        entry->updated_at = upd;

        int64_t score = (int64_t)level * 1000000LL + entry->file.access_count;
        fm_heap_push(&heap, score, fid, entry);
    }
    sqlite3_finalize(stmt);

    FmHeapItem top;
    while (fm_heap_pop(&heap, &top)) {
        FmPriorityEntry *e = (FmPriorityEntry *)top.data;
        if (!e) continue;
        if (out_list->count == out_list->cap) {
            size_t ncap = out_list->cap == 0 ? 16 : out_list->cap * 2;
            FmPriorityEntry *ni = (FmPriorityEntry *)fm_realloc(
                out_list->items, ncap * sizeof(FmPriorityEntry));
            if (!ni) { fm_free((void **)&e); continue; }
            out_list->items = ni;
            out_list->cap = ncap;
        }
        out_list->items[out_list->count++] = *e;
        fm_free((void **)&e);
    }

    fm_heap_destroy(&heap, free);
    return true;
}

bool fm_priority_list_to_json(const FmPriorityList *list, FmStrBuf *sb) {
    if (!list || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "total", (int64_t)list->count, true);
    fm_strbuf_append(sb, "\"priority_files\":[");
    for (size_t i = 0; i < list->count; i++) {
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_strbuf_append_char(sb, '{');
        fm_strbuf_append(sb, "\"file\":");
        fm_model_file_to_json(&list->items[i].file, sb);
        fm_strbuf_append_char(sb, ',');
        fm_json_kv_i64(sb, "priority_level", list->items[i].priority_level, true);
        fm_json_kv_str(sb, "note", list->items[i].note, true);
        fm_json_kv_i64(sb, "updated_at", list->items[i].updated_at, false);
        fm_strbuf_append_char(sb, '}');
    }
    fm_strbuf_append(sb, "]}");
    return true;
}
