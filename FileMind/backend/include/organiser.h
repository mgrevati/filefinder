#ifndef FILEMIND_ORGANISER_H
#define FILEMIND_ORGANISER_H

#include "database.h"
#include "operations.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int64_t file_id;
    char    filename[FM_MAX_NAME];
    char    source_path[FM_MAX_PATH];
    char    destination_path[FM_MAX_PATH];
    char    category_name[64];
    bool    executed;
} FmOrganiseItem;

typedef struct {
    int64_t         plan_id;
    char            plan_uid[64];
    char            target_root[FM_MAX_PATH];
    char            strategy[32]; /* CATEGORY_DATE or CATEGORY_EXT */
    char            status[16];
    FmOrganiseItem *items;
    size_t          item_count;
} FmOrganisePlan;

void fm_organise_plan_free(FmOrganisePlan *plan);

/* Analyse indexed files & generate preview without modifying disk */
bool fm_organiser_preview(FmDatabase *db, const char *target_root,
                          const char *strategy, FmOrganisePlan *out_plan,
                          char *err_buf, size_t err_size);

/* Execute a previewed plan ONLY when approved == true */
bool fm_organiser_execute(FmDatabase *db, FmOpManager *ops, const char *plan_uid,
                          bool approved, int64_t *out_moved_count,
                          char *err_buf, size_t err_size);

bool fm_organise_plan_to_json(const FmOrganisePlan *plan, FmStrBuf *sb);

#endif /* FILEMIND_ORGANISER_H */
