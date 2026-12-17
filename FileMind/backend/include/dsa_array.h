#ifndef FILEMIND_DSA_ARRAY_H
#define FILEMIND_DSA_ARRAY_H

#include <stdbool.h>
#include <stddef.h>

typedef int  (*FmArrayCmpFn)(const void *a, const void *b);
typedef void (*FmFreeFn)(void *item);

typedef struct {
    void **items;
    size_t count;
    size_t cap;
} FmDynArray;

bool   fm_array_init(FmDynArray *arr, size_t initial_cap);
bool   fm_array_push(FmDynArray *arr, void *item);
void  *fm_array_get(const FmDynArray *arr, size_t index);
bool   fm_array_set(FmDynArray *arr, size_t index, void *item);
void  *fm_array_remove_at(FmDynArray *arr, size_t index);
void   fm_array_sort(FmDynArray *arr, FmArrayCmpFn cmp);
int    fm_array_binary_search(const FmDynArray *arr, const void *target, FmArrayCmpFn cmp);
void   fm_array_clear(FmDynArray *arr, FmFreeFn free_fn);
void   fm_array_destroy(FmDynArray *arr, FmFreeFn free_fn);

#endif /* FILEMIND_DSA_ARRAY_H */
