#include "dsa_hashtable.h"
#include "utils.h"
#include <string.h>

/* FNV-1a 64-bit hash */
static uint64_t fnv1a_hash(const char *str) {
    uint64_t h = 14695981039346656037ULL;
    for (const unsigned char *p = (const unsigned char *)str; *p; p++) {
        h ^= (uint64_t)(*p);
        h *= 1099511628211ULL;
    }
    return h;
}

static bool ht_rehash(FmHashTable *ht, size_t new_buckets) {
    FmHTEntry **nb = (FmHTEntry **)fm_calloc(new_buckets, sizeof(FmHTEntry *));
    if (!nb) return false;

    for (size_t i = 0; i < ht->bucket_count; i++) {
        FmHTEntry *cur = ht->buckets[i];
        while (cur) {
            FmHTEntry *nxt = cur->next;
            size_t idx = (size_t)(fnv1a_hash(cur->key) % new_buckets);
            cur->next = nb[idx];
            nb[idx] = cur;
            cur = nxt;
        }
    }
    fm_free((void **)&ht->buckets);
    ht->buckets = nb;
    ht->bucket_count = new_buckets;
    return true;
}

bool fm_ht_init(FmHashTable *ht, size_t initial_buckets, FmHTFreeFn free_fn) {
    if (!ht) return false;
    if (initial_buckets < 16) initial_buckets = 16;
    ht->buckets = (FmHTEntry **)fm_calloc(initial_buckets, sizeof(FmHTEntry *));
    if (!ht->buckets) return false;
    ht->bucket_count = initial_buckets;
    ht->item_count = 0;
    ht->free_fn = free_fn;
    return true;
}

bool fm_ht_insert(FmHashTable *ht, const char *key, void *value) {
    if (!ht || !key) return false;
    if ((ht->item_count + 1) * 4 > ht->bucket_count * 3) {
        ht_rehash(ht, ht->bucket_count * 2);
    }

    size_t idx = (size_t)(fnv1a_hash(key) % ht->bucket_count);
    for (FmHTEntry *cur = ht->buckets[idx]; cur; cur = cur->next) {
        if (strcmp(cur->key, key) == 0) {
            if (ht->free_fn && cur->value && cur->value != value) {
                ht->free_fn(cur->value);
            }
            cur->value = value;
            return true;
        }
    }

    FmHTEntry *entry = (FmHTEntry *)fm_malloc(sizeof(FmHTEntry));
    if (!entry) return false;
    entry->key = fm_strdup(key);
    if (!entry->key) {
        fm_free((void **)&entry);
        return false;
    }
    entry->value = value;
    entry->next = ht->buckets[idx];
    ht->buckets[idx] = entry;
    ht->item_count++;
    return true;
}

void *fm_ht_get(const FmHashTable *ht, const char *key) {
    if (!ht || !key || ht->bucket_count == 0) return NULL;
    size_t idx = (size_t)(fnv1a_hash(key) % ht->bucket_count);
    for (FmHTEntry *cur = ht->buckets[idx]; cur; cur = cur->next) {
        if (strcmp(cur->key, key) == 0) {
            return cur->value;
        }
    }
    return NULL;
}

bool fm_ht_contains(const FmHashTable *ht, const char *key) {
    if (!ht || !key || ht->bucket_count == 0) return false;
    size_t idx = (size_t)(fnv1a_hash(key) % ht->bucket_count);
    for (FmHTEntry *cur = ht->buckets[idx]; cur; cur = cur->next) {
        if (strcmp(cur->key, key) == 0) return true;
    }
    return false;
}

bool fm_ht_remove(FmHashTable *ht, const char *key) {
    if (!ht || !key || ht->bucket_count == 0) return false;
    size_t idx = (size_t)(fnv1a_hash(key) % ht->bucket_count);
    FmHTEntry *prev = NULL;
    FmHTEntry *cur = ht->buckets[idx];
    while (cur) {
        if (strcmp(cur->key, key) == 0) {
            if (prev) prev->next = cur->next;
            else ht->buckets[idx] = cur->next;
            if (ht->free_fn && cur->value) ht->free_fn(cur->value);
            fm_free((void **)&cur->key);
            fm_free((void **)&cur);
            ht->item_count--;
            return true;
        }
        prev = cur;
        cur = cur->next;
    }
    return false;
}

void fm_ht_foreach(const FmHashTable *ht, FmHTVisitFn visit, void *ctx) {
    if (!ht || !visit) return;
    for (size_t i = 0; i < ht->bucket_count; i++) {
        for (FmHTEntry *cur = ht->buckets[i]; cur; cur = cur->next) {
            visit(cur->key, cur->value, ctx);
        }
    }
}

size_t fm_ht_size(const FmHashTable *ht) {
    return ht ? ht->item_count : 0;
}

void fm_ht_destroy(FmHashTable *ht) {
    if (!ht) return;
    for (size_t i = 0; i < ht->bucket_count; i++) {
        FmHTEntry *cur = ht->buckets[i];
        while (cur) {
            FmHTEntry *nxt = cur->next;
            if (ht->free_fn && cur->value) ht->free_fn(cur->value);
            fm_free((void **)&cur->key);
            fm_free((void **)&cur);
            cur = nxt;
        }
    }
    fm_free((void **)&ht->buckets);
    ht->bucket_count = 0;
    ht->item_count = 0;
}
