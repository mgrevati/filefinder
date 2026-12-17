#ifndef FILEMIND_CONTENT_SEARCH_H
#define FILEMIND_CONTENT_SEARCH_H

#include "database.h"
#include "file_model.h"
#include "utils.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Modular extractor callback signature for future format plugins */
typedef bool (*FmContentExtractorFn)(const char *path, FmStrBuf *out_text);

typedef struct {
    FmFileRecord file;
    char         format[32];
    int64_t      word_count;
    char         snippet[320];
} FmContentSearchHit;

typedef struct {
    FmContentSearchHit *items;
    size_t              count;
    size_t              cap;
} FmContentSearchResults;

void fm_content_results_init(FmContentSearchResults *res);
void fm_content_results_free(FmContentSearchResults *res);

/* Register additional format extractors dynamically */
bool fm_content_register_extractor(const char *extension, const char *format_name,
                                   FmContentExtractorFn fn);

/* Extract and index text for a single file (plain text, source code, PDF) */
bool fm_content_index_file(FmDatabase *db, int64_t file_id, const char *path, const char *extension);

/* Search indexed document content by keyword */
bool fm_content_search(FmDatabase *db, const char *query, int limit, FmContentSearchResults *out_res);
bool fm_content_results_to_json(const FmContentSearchResults *res, FmStrBuf *sb);

#endif /* FILEMIND_CONTENT_SEARCH_H */
