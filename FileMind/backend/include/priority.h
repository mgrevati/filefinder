#ifndef FILEMIND_PRIORITY_H
#define FILEMIND_PRIORITY_H

#include "database.h"
#include "file_model.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    FmFileRecord file;
    int          priority_level; /* 1=Low, 2=Medium, 3=High, 4=Critical */
    char         note[256];
    int64_t      updated_at;
} FmPriorityEntry;

typedef struct {
    FmPriorityEntry *items;
    size_t           count;
    size_t           cap;
} FmPriorityList;

void fm_priority_list_init(FmPriorityList *list);
void fm_priority_list_free(FmPriorityList *list);

bool fm_priority_set(FmDatabase *db, int64_t file_id, int priority_level, const char *note);
bool fm_priority_remove(FmDatabase *db, int64_t file_id);
bool fm_priority_list(FmDatabase *db, int min_level, FmPriorityList *out_list);
bool fm_priority_list_to_json(const FmPriorityList *list, FmStrBuf *sb);

#endif /* FILEMIND_PRIORITY_H */
