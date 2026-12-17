#ifndef FILEMIND_STORAGE_H
#define FILEMIND_STORAGE_H

#include "database.h"
#include "dsa_list.h"
#include "file_model.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int     category_id;
    char    category_name[64];
    int64_t file_count;
    int64_t total_bytes;
} FmCategoryStat;

typedef struct {
    int64_t        total_files;
    int64_t        total_size_bytes;
    int64_t        duplicate_file_count;
    int64_t        potential_duplicate_savings;
    FmCategoryStat categories[8];
    size_t         category_count;
    FmFileList     largest_files;
    FmFileList     recent_modified;
    FmFileList     frequent_accessed;
} FmStorageDashboard;

void fm_storage_dashboard_init(FmStorageDashboard *dash);
void fm_storage_dashboard_free(FmStorageDashboard *dash);

bool fm_storage_get_dashboard(FmDatabase *db, int top_n, FmStorageDashboard *out_dash);
bool fm_storage_get_largest(FmDatabase *db, int limit, FmFileList *out_files);
bool fm_storage_get_categories(FmDatabase *db, FmCategoryStat out_stats[8], size_t *out_count);

/* Doubly Linked List LRU tracker for recently accessed files */
void fm_storage_record_recent_access(FmDList *recent_lru, const FmFileRecord *rec);

bool fm_storage_dashboard_to_json(const FmStorageDashboard *dash, FmStrBuf *sb);

#endif /* FILEMIND_STORAGE_H */
