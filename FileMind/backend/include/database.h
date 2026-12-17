#ifndef FILEMIND_DATABASE_H
#define FILEMIND_DATABASE_H

#include <sqlite3.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    sqlite3 *conn;
    char     db_path[1024];
    char     trash_dir[1024];
} FmDatabase;

/* Lifecycle */
bool fm_db_open(FmDatabase *db, const char *db_path);
void fm_db_close(FmDatabase *db);
bool fm_db_init_schema(FmDatabase *db, const char *schema_sql_path);

/* Transaction helpers */
bool fm_db_begin(FmDatabase *db);
bool fm_db_commit(FmDatabase *db);
bool fm_db_rollback(FmDatabase *db);

/* Approved directory management & security validation */
bool fm_db_add_approved_root(FmDatabase *db, const char *root_path, const char *label);
bool fm_db_is_path_approved(FmDatabase *db, const char *path);
bool fm_db_list_approved_roots(FmDatabase *db, char ***out_roots, size_t *out_count);
void fm_db_free_roots(char **roots, size_t count);

/* Trash directory configuration */
void fm_db_set_trash_dir(FmDatabase *db, const char *trash_dir);

#endif /* FILEMIND_DATABASE_H */
