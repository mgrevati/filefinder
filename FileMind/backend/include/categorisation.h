#ifndef FILEMIND_CATEGORISATION_H
#define FILEMIND_CATEGORISATION_H

#include "database.h"
#include "file_model.h"
#include <stdbool.h>
#include <stddef.h>

/* Determine category using both magic-byte signatures and file extension */
FmCategoryId fm_categorise_file(const char *path, const char *extension);

/* Extract normalized keyword tags from filename & category and store in file_tags */
bool fm_categorise_extract_auto_tags(FmDatabase *db, int64_t file_id,
                                     const char *filename, const char *category_name);

#endif /* FILEMIND_CATEGORISATION_H */
