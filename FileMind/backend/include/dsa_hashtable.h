#ifndef FILEMIND_DSA_HASHTABLE_H
#define FILEMIND_DSA_HASHTABLE_H

#include <stdbool.h>
#include <stddef.h>

typedef void (*FmHTFreeFn)(void *value);
typedef void (*FmHTVisitFn)(const char *key, void *value, void *ctx);

typedef struct FmHTEntry {
    char             *key;
    void             *value;
    struct FmHTEntry *next;
} FmHTEntry;

typedef struct {
    FmHTEntry **buckets;
    size_t      bucket_count;
    size_t      item_count;
    FmHTFreeFn  free_fn;
} FmHashTable;

bool   fm_ht_init(FmHashTable *ht, size_t initial_buckets, FmHTFreeFn free_fn);
bool   fm_ht_insert(FmHashTable *ht, const char *key, void *value);
void  *fm_ht_get(const FmHashTable *ht, const char *key);
bool   fm_ht_contains(const FmHashTable *ht, const char *key);
bool   fm_ht_remove(FmHashTable *ht, const char *key);
void   fm_ht_foreach(const FmHashTable *ht, FmHTVisitFn visit, void *ctx);
size_t fm_ht_size(const FmHashTable *ht);
void   fm_ht_destroy(FmHashTable *ht);

#endif /* FILEMIND_DSA_HASHTABLE_H */
