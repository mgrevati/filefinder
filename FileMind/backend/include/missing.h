#ifndef FILEMIND_MISSING_H
#define FILEMIND_MISSING_H

#include "database.h"
#include "file_model.h"
#include "utils.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int64_t checked_count;
    int64_t newly_missing_count;
    int64_t recovered_count;
    FmFileList missing_files;
} FmMissingReport;

void fm_missing_report_init(FmMissingReport *rep);
void fm_missing_report_free(FmMissingReport *rep);

/* Verify active indexed paths against filesystem, mark missing, preserve metadata */
bool fm_missing_detect(FmDatabase *db, FmMissingReport *out_report);
bool fm_missing_list(FmDatabase *db, FmFileList *out_files);
bool fm_missing_report_to_json(const FmMissingReport *rep, FmStrBuf *sb);

#endif /* FILEMIND_MISSING_H */
