#ifndef FILEMIND_DSA_HEAP_H
#define FILEMIND_DSA_HEAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int64_t score; /* e.g., size_bytes or priority_level */
    int64_t id;
    void   *data;
} FmHeapItem;

typedef void (*FmHeapFreeFn)(void *data);

typedef struct {
    FmHeapItem *items;
    size_t      count;
    size_t      cap;
    bool        is_max_heap;
} FmHeap;

bool   fm_heap_init(FmHeap *heap, size_t initial_cap, bool is_max_heap);
bool   fm_heap_push(FmHeap *heap, int64_t score, int64_t id, void *data);
bool   fm_heap_pop(FmHeap *heap, FmHeapItem *out_item);
bool   fm_heap_peek(const FmHeap *heap, FmHeapItem *out_item);
bool   fm_heap_is_empty(const FmHeap *heap);
size_t fm_heap_size(const FmHeap *heap);
void   fm_heap_destroy(FmHeap *heap, FmHeapFreeFn free_fn);

#endif /* FILEMIND_DSA_HEAP_H */
