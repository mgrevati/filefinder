#include "operations.h"
#include "file_model.h"
#include "history.h"
#include "json_utils.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void fm_ops_init(FmOpManager *mgr) {
    if (!mgr) return;
    fm_stack_init(&mgr->undo_stack);
    fm_stack_init(&mgr->redo_stack);
    mgr->initialized = true;
}

void fm_ops_destroy(FmOpManager *mgr) {
    if (!mgr || !mgr->initialized) return;
    fm_stack_destroy(&mgr->undo_stack, free);
    fm_stack_destroy(&mgr->redo_stack, free);
    mgr->initialized = false;
}

bool fm_ops_record(FmDatabase *db, FmOpManager *mgr, int64_t file_id,
                   const char *batch_id, const char *op_type,
                   const char *original_path, const char *destination_path) {
    if (!db || !db->conn || !op_type || !original_path || !destination_path) return false;

    int64_t now = fm_platform_now_sec();
    const char *sql =
        "INSERT INTO file_operations (batch_id, file_id, operation_type, original_path, "
        "destination_path, undone, created_at) VALUES (?, ?, ?, ?, ?, 0, ?);";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) return false;
    sqlite3_bind_text(stmt, 1, batch_id ? batch_id : "", -1, SQLITE_TRANSIENT);
    if (file_id > 0) sqlite3_bind_int64(stmt, 2, file_id);
    else sqlite3_bind_null(stmt, 2);
    sqlite3_bind_text(stmt, 3, op_type, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, original_path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, destination_path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 6, now);

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return false;

    int64_t op_id = sqlite3_last_insert_rowid(db->conn);
    if (mgr && mgr->initialized) {
        FmFileOp *op = (FmFileOp *)fm_calloc(1, sizeof(FmFileOp));
        if (op) {
            op->op_id = op_id;
            op->file_id = file_id;
            fm_strlcpy(op->batch_id, batch_id ? batch_id : "", sizeof(op->batch_id));
            fm_strlcpy(op->operation_type, op_type, sizeof(op->operation_type));
            fm_strlcpy(op->original_path, original_path, sizeof(op->original_path));
            fm_strlcpy(op->destination_path, destination_path, sizeof(op->destination_path));
            op->created_at = now;
            fm_stack_push(&mgr->undo_stack, op);
            fm_stack_clear(&mgr->redo_stack, free);
        }
    }
    return true;
}

static void mark_op_undone(FmDatabase *db, int64_t op_id, int undone) {
    const char *sql = "UPDATE file_operations SET undone = ? WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, undone);
        sqlite3_bind_int64(stmt, 2, op_id);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

bool fm_ops_undo(FmDatabase *db, FmOpManager *mgr, FmFileOp *out_op,
                 char *err_buf, size_t err_size) {
    if (!db || !db->conn || !mgr || !mgr->initialized) return false;
    if (fm_stack_is_empty(&mgr->undo_stack)) {
        if (err_buf) snprintf(err_buf, err_size, "Nothing to undo");
        return false;
    }

    FmFileOp *op = (FmFileOp *)fm_stack_peek(&mgr->undo_stack);
    if (!op) return false;

    if (!fm_platform_file_exists(op->destination_path)) {
        if (err_buf) snprintf(err_buf, err_size, "Cannot undo: destination file missing (%s)", op->destination_path);
        return false;
    }
    if (fm_platform_file_exists(op->original_path)) {
        if (err_buf) snprintf(err_buf, err_size, "Cannot undo: original path already occupied (%s)", op->original_path);
        return false;
    }
    if (!fm_db_is_path_approved(db, op->original_path)) {
        if (err_buf) snprintf(err_buf, err_size, "Cannot undo: original path outside approved roots");
        return false;
    }

    if (!fm_platform_move_file(op->destination_path, op->original_path, err_buf, err_size)) {
        return false;
    }

    fm_stack_pop(&mgr->undo_stack);
    mark_op_undone(db, op->op_id, 1);

    if (op->file_id > 0) {
        if (strcmp(op->operation_type, "TRASH") == 0) {
            fm_model_update_file_status(db, op->file_id, "ACTIVE");
            sqlite3_stmt *rstmt = NULL;
            if (sqlite3_prepare_v2(db->conn,
                    "UPDATE recycle_bin SET restored = 1, restored_at = ? WHERE trash_path = ?;",
                    -1, &rstmt, NULL) == SQLITE_OK) {
                sqlite3_bind_int64(rstmt, 1, fm_platform_now_sec());
                sqlite3_bind_text(rstmt, 2, op->destination_path, -1, SQLITE_TRANSIENT);
                sqlite3_step(rstmt);
                sqlite3_finalize(rstmt);
            }
        } else {
            fm_model_update_file_path_and_status(db, op->file_id, op->original_path, "ACTIVE");
        }
        FmFileRecord rec;
        if (fm_model_get_file_by_id(db, op->file_id, &rec)) {
            fm_history_record(db, op->file_id, "UNDO", op->destination_path, op->original_path,
                              rec.size_bytes, rec.modified_at, rec.sha256_hash,
                              "Operation reversed via Undo stack");
        }
    }

    if (out_op) *out_op = *op;
    fm_stack_push(&mgr->redo_stack, op);
    return true;
}

bool fm_ops_redo(FmDatabase *db, FmOpManager *mgr, FmFileOp *out_op,
                 char *err_buf, size_t err_size) {
    if (!db || !db->conn || !mgr || !mgr->initialized) return false;
    if (fm_stack_is_empty(&mgr->redo_stack)) {
        if (err_buf) snprintf(err_buf, err_size, "Nothing to redo");
        return false;
    }

    FmFileOp *op = (FmFileOp *)fm_stack_peek(&mgr->redo_stack);
    if (!op) return false;

    if (!fm_platform_file_exists(op->original_path)) {
        if (err_buf) snprintf(err_buf, err_size, "Cannot redo: original file missing (%s)", op->original_path);
        return false;
    }
    if (fm_platform_file_exists(op->destination_path)) {
        if (err_buf) snprintf(err_buf, err_size, "Cannot redo: destination path already occupied (%s)", op->destination_path);
        return false;
    }

    if (!fm_platform_move_file(op->original_path, op->destination_path, err_buf, err_size)) {
        return false;
    }

    fm_stack_pop(&mgr->redo_stack);
    mark_op_undone(db, op->op_id, 0);

    if (op->file_id > 0) {
        if (strcmp(op->operation_type, "TRASH") == 0) {
            fm_model_update_file_status(db, op->file_id, "TRASHED");
            sqlite3_stmt *rstmt = NULL;
            if (sqlite3_prepare_v2(db->conn,
                    "UPDATE recycle_bin SET restored = 0, restored_at = 0 WHERE trash_path = ?;",
                    -1, &rstmt, NULL) == SQLITE_OK) {
                sqlite3_bind_text(rstmt, 1, op->destination_path, -1, SQLITE_TRANSIENT);
                sqlite3_step(rstmt);
                sqlite3_finalize(rstmt);
            }
        } else {
            fm_model_update_file_path_and_status(db, op->file_id, op->destination_path, "ACTIVE");
        }
        FmFileRecord rec;
        if (fm_model_get_file_by_id(db, op->file_id, &rec)) {
            fm_history_record(db, op->file_id, "REDO", op->original_path, op->destination_path,
                              rec.size_bytes, rec.modified_at, rec.sha256_hash,
                              "Operation re-applied via Redo stack");
        }
    }

    if (out_op) *out_op = *op;
    fm_stack_push(&mgr->undo_stack, op);
    return true;
}

bool fm_ops_op_to_json(const FmFileOp *op, FmStrBuf *sb) {
    if (!op || !sb) return false;
    fm_strbuf_append_char(sb, '{');
    fm_json_kv_i64(sb, "op_id", op->op_id, true);
    fm_json_kv_i64(sb, "file_id", op->file_id, true);
    fm_json_kv_str(sb, "batch_id", op->batch_id, true);
    fm_json_kv_str(sb, "operation_type", op->operation_type, true);
    fm_json_kv_str(sb, "original_path", op->original_path, true);
    fm_json_kv_str(sb, "destination_path", op->destination_path, true);
    fm_json_kv_i64(sb, "created_at", op->created_at, false);
    fm_strbuf_append_char(sb, '}');
    return true;
}
