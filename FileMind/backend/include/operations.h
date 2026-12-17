#ifndef FILEMIND_OPERATIONS_H
#define FILEMIND_OPERATIONS_H

#include "database.h"
#include "dsa_stack.h"
#include "utils.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int64_t op_id;
    int64_t file_id;
    char    batch_id[64];
    char    operation_type[32]; /* MOVE, ORGANISE, RENAME, TRASH */
    char    original_path[FM_MAX_PATH];
    char    destination_path[FM_MAX_PATH];
    int64_t created_at;
} FmFileOp;

typedef struct {
    FmStack undo_stack;
    FmStack redo_stack;
    bool    initialized;
} FmOpManager;

void fm_ops_init(FmOpManager *mgr);
void fm_ops_destroy(FmOpManager *mgr);

/* Record a performed file operation in SQLite and push to undo stack */
bool fm_ops_record(FmDatabase *db, FmOpManager *mgr, int64_t file_id,
                   const char *batch_id, const char *op_type,
                   const char *original_path, const char *destination_path);

/* Undo / Redo top operation (validates file existence & approved paths) */
bool fm_ops_undo(FmDatabase *db, FmOpManager *mgr, FmFileOp *out_op,
                 char *err_buf, size_t err_size);
bool fm_ops_redo(FmDatabase *db, FmOpManager *mgr, FmFileOp *out_op,
                 char *err_buf, size_t err_size);

bool fm_ops_op_to_json(const FmFileOp *op, FmStrBuf *sb);

#endif /* FILEMIND_OPERATIONS_H */
