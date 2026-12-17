#include "dsa_queue.h"
#include "utils.h"

void fm_queue_init(FmQueue *q) {
    if (!q) return;
    q->front = NULL;
    q->rear = NULL;
    q->count = 0;
}

bool fm_queue_enqueue(FmQueue *q, void *data) {
    if (!q) return false;
    FmQueueNode *node = (FmQueueNode *)fm_malloc(sizeof(FmQueueNode));
    if (!node) return false;
    node->data = data;
    node->next = NULL;
    if (q->rear) {
        q->rear->next = node;
        q->rear = node;
    } else {
        q->front = q->rear = node;
    }
    q->count++;
    return true;
}

void *fm_queue_dequeue(FmQueue *q) {
    if (!q || !q->front) return NULL;
    FmQueueNode *node = q->front;
    void *data = node->data;
    q->front = node->next;
    if (!q->front) q->rear = NULL;
    fm_free((void **)&node);
    q->count--;
    return data;
}

void *fm_queue_peek(const FmQueue *q) {
    if (!q || !q->front) return NULL;
    return q->front->data;
}

bool fm_queue_is_empty(const FmQueue *q) {
    return !q || q->count == 0;
}

size_t fm_queue_size(const FmQueue *q) {
    return q ? q->count : 0;
}

void fm_queue_clear(FmQueue *q, FmQueueFreeFn free_fn) {
    if (!q) return;
    while (q->front) {
        void *item = fm_queue_dequeue(q);
        if (free_fn && item) free_fn(item);
    }
}

void fm_queue_destroy(FmQueue *q, FmQueueFreeFn free_fn) {
    fm_queue_clear(q, free_fn);
}
