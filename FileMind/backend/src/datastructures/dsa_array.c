#include "dsa_array.h"
#include "utils.h"
#include <stdlib.h>

static FmArrayCmpFn g_sort_cmp = NULL;

static int array_qsort_adapter(const void *pa, const void *pb) {
    const void *a = *(const void *const *)pa;
    const void *b = *(const void *const *)pb;
    return g_sort_cmp(a, b);
}

bool fm_array_init(FmDynArray *arr, size_t initial_cap) {
    if (!arr) return false;
    if (initial_cap < 8) initial_cap = 8;
    arr->items = (void **)fm_calloc(initial_cap, sizeof(void *));
    if (!arr->items) return false;
    arr->count = 0;
    arr->cap = initial_cap;
    return true;
}

bool fm_array_push(FmDynArray *arr, void *item) {
    if (!arr) return false;
    if (arr->count == arr->cap) {
        size_t ncap = arr->cap == 0 ? 8 : arr->cap * 2;
        void **nitems = (void **)fm_realloc(arr->items, ncap * sizeof(void *));
        if (!nitems) return false;
        arr->items = nitems;
        arr->cap = ncap;
    }
    arr->items[arr->count++] = item;
    return true;
}

void *fm_array_get(const FmDynArray *arr, size_t index) {
    if (!arr || index >= arr->count) return NULL;
    return arr->items[index];
}

bool fm_array_set(FmDynArray *arr, size_t index, void *item) {
    if (!arr || index >= arr->count) return false;
    arr->items[index] = item;
    return true;
}

void *fm_array_remove_at(FmDynArray *arr, size_t index) {
    if (!arr || index >= arr->count) return NULL;
    void *removed = arr->items[index];
    for (size_t i = index; i + 1 < arr->count; i++) {
        arr->items[i] = arr->items[i + 1];
    }
    arr->count--;
    return removed;
}

void fm_array_sort(FmDynArray *arr, FmArrayCmpFn cmp) {
    if (!arr || !cmp || arr->count < 2) return;
    g_sort_cmp = cmp;
    qsort(arr->items, arr->count, sizeof(void *), array_qsort_adapter);
}

int fm_array_binary_search(const FmDynArray *arr, const void *target, FmArrayCmpFn cmp) {
    if (!arr || !cmp || arr->count == 0) return -1;
    size_t lo = 0;
    size_t hi = arr->count - 1;
    while (lo <= hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = cmp(arr->items[mid], target);
        if (c == 0) return (int)mid;
        if (c < 0) {
            lo = mid + 1;
        } else {
            if (mid == 0) break;
            hi = mid - 1;
        }
    }
    return -1;
}

void fm_array_clear(FmDynArray *arr, FmFreeFn free_fn) {
    if (!arr) return;
    if (free_fn) {
        for (size_t i = 0; i < arr->count; i++) {
            free_fn(arr->items[i]);
        }
    }
    arr->count = 0;
}

void fm_array_destroy(FmDynArray *arr, FmFreeFn free_fn) {
    if (!arr) return;
    fm_array_clear(arr, free_fn);
    fm_free((void **)&arr->items);
    arr->cap = 0;
}
