#include "dsa_heap.h"
#include "utils.h"

static bool heap_better(const FmHeap *h, const FmHeapItem *a, const FmHeapItem *b) {
    return h->is_max_heap ? (a->score > b->score) : (a->score < b->score);
}

static void heap_swap(FmHeapItem *a, FmHeapItem *b) {
    FmHeapItem tmp = *a;
    *a = *b;
    *b = tmp;
}

bool fm_heap_init(FmHeap *heap, size_t initial_cap, bool is_max_heap) {
    if (!heap) return false;
    if (initial_cap < 8) initial_cap = 8;
    heap->items = (FmHeapItem *)fm_calloc(initial_cap, sizeof(FmHeapItem));
    if (!heap->items) return false;
    heap->count = 0;
    heap->cap = initial_cap;
    heap->is_max_heap = is_max_heap;
    return true;
}

bool fm_heap_push(FmHeap *heap, int64_t score, int64_t id, void *data) {
    if (!heap) return false;
    if (heap->count == heap->cap) {
        size_t ncap = heap->cap == 0 ? 8 : heap->cap * 2;
        FmHeapItem *nitems = (FmHeapItem *)fm_realloc(heap->items, ncap * sizeof(FmHeapItem));
        if (!nitems) return false;
        heap->items = nitems;
        heap->cap = ncap;
    }

    size_t idx = heap->count++;
    heap->items[idx].score = score;
    heap->items[idx].id = id;
    heap->items[idx].data = data;

    while (idx > 0) {
        size_t parent = (idx - 1) / 2;
        if (heap_better(heap, &heap->items[idx], &heap->items[parent])) {
            heap_swap(&heap->items[idx], &heap->items[parent]);
            idx = parent;
        } else {
            break;
        }
    }
    return true;
}

bool fm_heap_pop(FmHeap *heap, FmHeapItem *out_item) {
    if (!heap || heap->count == 0) return false;
    if (out_item) *out_item = heap->items[0];

    heap->count--;
    if (heap->count > 0) {
        heap->items[0] = heap->items[heap->count];
        size_t idx = 0;
        while (true) {
            size_t left = 2 * idx + 1;
            size_t right = 2 * idx + 2;
            size_t best = idx;
            if (left < heap->count && heap_better(heap, &heap->items[left], &heap->items[best])) {
                best = left;
            }
            if (right < heap->count && heap_better(heap, &heap->items[right], &heap->items[best])) {
                best = right;
            }
            if (best == idx) break;
            heap_swap(&heap->items[idx], &heap->items[best]);
            idx = best;
        }
    }
    return true;
}

bool fm_heap_peek(const FmHeap *heap, FmHeapItem *out_item) {
    if (!heap || heap->count == 0) return false;
    if (out_item) *out_item = heap->items[0];
    return true;
}

bool fm_heap_is_empty(const FmHeap *heap) {
    return !heap || heap->count == 0;
}

size_t fm_heap_size(const FmHeap *heap) {
    return heap ? heap->count : 0;
}

void fm_heap_destroy(FmHeap *heap, FmHeapFreeFn free_fn) {
    if (!heap) return;
    if (free_fn) {
        for (size_t i = 0; i < heap->count; i++) {
            if (heap->items[i].data) free_fn(heap->items[i].data);
        }
    }
    fm_free((void **)&heap->items);
    heap->count = 0;
    heap->cap = 0;
}
