#include "missing.h"
#include "history.h"
#include "json_utils.h"
#include "platform.h"
#include <string.h>

void fm_missing_report_init(FmMissingReport *rep) {
    if (!rep) return;
    memset(rep, 0, sizeof(*rep));
    fm_file_list_init(&rep->missing_files);
}

void fm_missing_report_free(FmMissingReport *rep) {
    if (!rep) return;
    fm_file_list_free(&rep->missing_files);
}

bool fm_missing_detect(FmDatabase *db, FmMissingReport *out_report) {
    if (!db || !db->conn || !out_report) return false;

    FmFileList all;
    fm_file_list_init(&all);
    if (!fm_model_list_files(db, "ALL", 0, 50000, 0, &all, NULL)) {
        fm_file_list_free(&all);
        return false;
    }

    int64_t now = fm_platform_now_sec();
    fm_db_begin(db);
    for (size_t i = 0; i < all.count; i++) {
        FmFileRecord *f = &all.items[i];
        if (strcmp(f->status, "TRASHED") == 0) continue;

        out_report->checked_count++;
        bool exists = fm_platform_file_exists(f->path);

        if (strcmp(f->status, "ACTIVE") == 0 && !exists) {
            fm_model_update_file_status(db, f->id, "MISSING");
            fm_history_record(db, f->id, "MISSING", f->path, "",
                              f->size_bytes, f->modified_at, f->sha256_hash,
                              "File missing from disk; historical metadata preserved");
            out_report->newly_missing_count++;
            fm_strlcpy(f->status, "MISSING", sizeof(f->status));
            fm_file_list_push(&out_report->missing_files, f);
        } else if (strcmp(f->status, "MISSING") == 0) {
            if (exists) {
                fm_model_update_file_status(db, f->id, "ACTIVE");
                fm_history_record(db, f->id, "RESTORED", "", f->path,
                                  f->size_bytes, f->modified_at, f->sha256_hash,
                                  "Previously missing file re-appeared at indexed path");
                out_report->recovered_count++;
            } else {
                fm_file_list_push(&out_report->missing_files, f);
            }
        } else {
            fm_model_touch_verified(db, f->id, now);
        }
    }
    fm_db_commit(db);
    fm_file_list_free(&all);
    return true;
}

bool fm_missing_list(FmDatabase *db, FmFileList *out_files) {
    if (!db || !out_files) return false;
    return fm_model_list_files(db, "MISSING", 0, 1000, 0, out_files, NULL);
}

bool fm_missing_report_to_json(const FmMissingReport *rep, FmStrBuf *sb) {
    if (!rep || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "checked_count", rep->checked_count, true);
    fm_json_kv_i64(sb, "newly_missing_count", rep->newly_missing_count, true);
    fm_json_kv_i64(sb, "recovered_count", rep->recovered_count, true);
    fm_json_kv_i64(sb, "total_missing", (int64_t)rep->missing_files.count, true);
    fm_strbuf_append(sb, "\"missing_files\":[");
    for (size_t i = 0; i < rep->missing_files.count; i++) {
        if (i > 0) fm_strbuf_append_char(sb, ',');
        fm_model_file_to_json(&rep->missing_files.items[i], sb);
    }
    fm_strbuf_append(sb, "]}");
    return true;
}
