#ifndef FILEMIND_DSA_LIST_H
#define FILEMIND_DSA_LIST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void (*FmListFreeFn)(void *data);
typedef bool (*FmListPredFn)(const void *data, const void *ctx);
typedef void (*FmListVisitFn)(void *data, void *ctx);

/* Singly Linked List */
typedef struct FmSListNode {
    void               *data;
    struct FmSListNode *next;
} FmSListNode;

typedef struct {
    FmSListNode *head;
    FmSListNode *tail;
    size_t       count;
} FmSList;

void  fm_slist_init(FmSList *list);
bool  fm_slist_push_front(FmSList *list, void *data);
bool  fm_slist_push_back(FmSList *list, void *data);
void *fm_slist_find(const FmSList *list, FmListPredFn pred, const void *ctx);
bool  fm_slist_remove(FmSList *list, FmListPredFn pred, const void *ctx, FmListFreeFn free_fn);
void  fm_slist_traverse(FmSList *list, FmListVisitFn visit, void *ctx);
void  fm_slist_destroy(FmSList *list, FmListFreeFn free_fn);

/* Doubly Linked List (supports O(1) LRU promotion for recently accessed files) */
typedef struct FmDListNode {
    int64_t             key;
    void               *data;
    struct FmDListNode *prev;
    struct FmDListNode *next;
} FmDListNode;

typedef struct {
    FmDListNode *head;
    FmDListNode *tail;
    size_t       count;
    size_t       max_items; /* 0 = unlimited */
} FmDList;

void         fm_dlist_init(FmDList *list, size_t max_items);
FmDListNode *fm_dlist_push_front(FmDList *list, int64_t key, void *data, FmListFreeFn evict_free_fn);
FmDListNode *fm_dlist_find_by_key(const FmDList *list, int64_t key);
void         fm_dlist_move_to_front(FmDList *list, FmDListNode *node);
void        *fm_dlist_pop_back(FmDList *list);
bool         fm_dlist_remove_node(FmDList *list, FmDListNode *node, FmListFreeFn free_fn);
void         fm_dlist_traverse(FmDList *list, FmListVisitFn visit, void *ctx);
void         fm_dlist_destroy(FmDList *list, FmListFreeFn free_fn);

#endif /* FILEMIND_DSA_LIST_H */
