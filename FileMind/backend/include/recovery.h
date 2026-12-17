#ifndef FILEMIND_RECOVERY_H
#define FILEMIND_RECOVERY_H

#include "database.h"
#include "file_model.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char    approx_filename[FM_MAX_NAME];
    char    keyword[128];
    char    file_type[64];     /* category name or extension */
    int64_t approx_size_bytes; /* -1 = unset */
    double  size_tolerance_pct;/* e.g. 0.5 = +/-50% */
    int64_t modified_from;     /* 0 = unset */
    int64_t modified_to;       /* 0 = unset */
    char    topic[128];        /* project or topic keyword */
    int     limit;
} FmLostContextQuery;

typedef struct {
    FmFileRecord file;
    double       relevance_score;
    char         match_reasons[256];
} FmLostContextHit;

typedef struct {
    FmLostContextHit *items;
    size_t            count;
    size_t            cap;
} FmLostContextResults;

void fm_recovery_results_init(FmLostContextResults *res);
void fm_recovery_results_free(FmLostContextResults *res);

bool fm_recovery_lost_context(FmDatabase *db, const FmLostContextQuery *query,
                              FmLostContextResults *out_res);
bool fm_recovery_results_to_json(const FmLostContextResults *res, FmStrBuf *sb);

#endif /* FILEMIND_RECOVERY_H */
