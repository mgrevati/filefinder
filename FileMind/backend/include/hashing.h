#ifndef FILEMIND_HASHING_H
#define FILEMIND_HASHING_H

#include "database.h"
#include "file_model.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char       sha256_hash[65];
    int64_t    file_size;
    int64_t    potential_savings;
    FmFileList files;
} FmDuplicateGroup;

typedef struct {
    FmDuplicateGroup *groups;
    size_t            group_count;
    int64_t           total_duplicate_files;
    int64_t           total_potential_savings;
} FmDuplicateReport;

/* Compute SHA-256 hex digest using OpenSSL EVP streaming (64 KB buffer) */
bool fm_hash_file_sha256(const char *path, char out_hex[65]);

/* Compute & persist hashes for active files missing hashes */
int64_t fm_hash_compute_missing(FmDatabase *db);

/* Detect exact duplicate groups (never deletes files automatically) */
bool fm_duplicates_find(FmDatabase *db, FmDuplicateReport *out_report);
void fm_duplicates_free(FmDuplicateReport *report);
bool fm_duplicates_to_json(const FmDuplicateReport *report, FmStrBuf *sb);

#endif /* FILEMIND_HASHING_H */
