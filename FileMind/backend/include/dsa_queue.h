#ifndef FILEMIND_DSA_QUEUE_H
#define FILEMIND_DSA_QUEUE_H

#include <stdbool.h>
#include <stddef.h>

typedef void (*FmQueueFreeFn)(void *item);

typedef struct FmQueueNode {
    void               *data;
    struct FmQueueNode *next;
} FmQueueNode;

typedef struct {
    FmQueueNode *front;
    FmQueueNode *rear;
    size_t       count;
} FmQueue;

void   fm_queue_init(FmQueue *q);
bool   fm_queue_enqueue(FmQueue *q, void *data);
void  *fm_queue_dequeue(FmQueue *q);
void  *fm_queue_peek(const FmQueue *q);
bool   fm_queue_is_empty(const FmQueue *q);
size_t fm_queue_size(const FmQueue *q);
void   fm_queue_clear(FmQueue *q, FmQueueFreeFn free_fn);
void   fm_queue_destroy(FmQueue *q, FmQueueFreeFn free_fn);

#endif /* FILEMIND_DSA_QUEUE_H */
