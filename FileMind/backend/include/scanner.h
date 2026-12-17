#ifndef FILEMIND_SCANNER_H
#define FILEMIND_SCANNER_H

#include "database.h"
#include "utils.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int64_t scan_id;
    char    root_path[FM_MAX_PATH];
    char    status[16]; /* IDLE, RUNNING, COMPLETED, FAILED */
    int64_t dirs_scanned;
    int64_t files_scanned;
    int64_t files_added;
    int64_t files_updated;
    int64_t files_skipped;
    int64_t started_at;
    int64_t completed_at;
    char    error_message[FM_MAX_ERR];
} FmScanStatus;

/* Run an incremental recursive + queue-driven scan of an approved directory */
bool fm_scanner_scan(FmDatabase *db, const char *dir_path, bool compute_hashes,
                     bool extract_content, FmScanStatus *out_status);

/* Retrieve latest scan status */
bool fm_scanner_get_status(FmDatabase *db, FmScanStatus *out_status);
bool fm_scanner_status_to_json(const FmScanStatus *st, FmStrBuf *sb);

#endif /* FILEMIND_SCANNER_H */
