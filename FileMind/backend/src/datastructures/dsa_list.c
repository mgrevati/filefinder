#include "dsa_list.h"
#include "utils.h"

/* ---- Singly Linked List ---- */
void fm_slist_init(FmSList *list) {
    if (!list) return;
    list->head = NULL;
    list->tail = NULL;
    list->count = 0;
}

bool fm_slist_push_front(FmSList *list, void *data) {
    if (!list) return false;
    FmSListNode *node = (FmSListNode *)fm_malloc(sizeof(FmSListNode));
    if (!node) return false;
    node->data = data;
    node->next = list->head;
    list->head = node;
    if (!list->tail) list->tail = node;
    list->count++;
    return true;
}

bool fm_slist_push_back(FmSList *list, void *data) {
    if (!list) return false;
    FmSListNode *node = (FmSListNode *)fm_malloc(sizeof(FmSListNode));
    if (!node) return false;
    node->data = data;
    node->next = NULL;
    if (list->tail) {
        list->tail->next = node;
        list->tail = node;
    } else {
        list->head = list->tail = node;
    }
    list->count++;
    return true;
}

void *fm_slist_find(const FmSList *list, FmListPredFn pred, const void *ctx) {
    if (!list || !pred) return NULL;
    for (FmSListNode *cur = list->head; cur; cur = cur->next) {
        if (pred(cur->data, ctx)) return cur->data;
    }
    return NULL;
}

bool fm_slist_remove(FmSList *list, FmListPredFn pred, const void *ctx, FmListFreeFn free_fn) {
    if (!list || !pred) return false;
    FmSListNode *prev = NULL;
    FmSListNode *cur = list->head;
    while (cur) {
        if (pred(cur->data, ctx)) {
            if (prev) prev->next = cur->next;
            else list->head = cur->next;
            if (cur == list->tail) list->tail = prev;
            if (free_fn) free_fn(cur->data);
            fm_free((void **)&cur);
            list->count--;
            return true;
        }
        prev = cur;
        cur = cur->next;
    }
    return false;
}

void fm_slist_traverse(FmSList *list, FmListVisitFn visit, void *ctx) {
    if (!list || !visit) return;
    for (FmSListNode *cur = list->head; cur; cur = cur->next) {
        visit(cur->data, ctx);
    }
}

void fm_slist_destroy(FmSList *list, FmListFreeFn free_fn) {
    if (!list) return;
    FmSListNode *cur = list->head;
    while (cur) {
        FmSListNode *nxt = cur->next;
        if (free_fn) free_fn(cur->data);
        fm_free((void **)&cur);
        cur = nxt;
    }
    list->head = list->tail = NULL;
    list->count = 0;
}

/* ---- Doubly Linked List ---- */
void fm_dlist_init(FmDList *list, size_t max_items) {
    if (!list) return;
    list->head = NULL;
    list->tail = NULL;
    list->count = 0;
    list->max_items = max_items;
}

FmDListNode *fm_dlist_push_front(FmDList *list, int64_t key, void *data, FmListFreeFn evict_free_fn) {
    if (!list) return NULL;
    FmDListNode *existing = fm_dlist_find_by_key(list, key);
    if (existing) {
        if (evict_free_fn && existing->data != data) {
            evict_free_fn(existing->data);
        }
        existing->data = data;
        fm_dlist_move_to_front(list, existing);
        return existing;
    }

    FmDListNode *node = (FmDListNode *)fm_calloc(1, sizeof(FmDListNode));
    if (!node) return NULL;
    node->key = key;
    node->data = data;
    node->next = list->head;
    if (list->head) list->head->prev = node;
    list->head = node;
    if (!list->tail) list->tail = node;
    list->count++;

    if (list->max_items > 0 && list->count > list->max_items) {
        void *evicted = fm_dlist_pop_back(list);
        if (evict_free_fn && evicted) evict_free_fn(evicted);
    }
    return node;
}

FmDListNode *fm_dlist_find_by_key(const FmDList *list, int64_t key) {
    if (!list) return NULL;
    for (FmDListNode *cur = list->head; cur; cur = cur->next) {
        if (cur->key == key) return cur;
    }
    return NULL;
}

void fm_dlist_move_to_front(FmDList *list, FmDListNode *node) {
    if (!list || !node || list->head == node) return;
    if (node->prev) node->prev->next = node->next;
    if (node->next) node->next->prev = node->prev;
    if (list->tail == node) list->tail = node->prev;

    node->prev = NULL;
    node->next = list->head;
    if (list->head) list->head->prev = node;
    list->head = node;
    if (!list->tail) list->tail = node;
}

void *fm_dlist_pop_back(FmDList *list) {
    if (!list || !list->tail) return NULL;
    FmDListNode *node = list->tail;
    void *data = node->data;
    if (node->prev) node->prev->next = NULL;
    else list->head = NULL;
    list->tail = node->prev;
    fm_free((void **)&node);
    list->count--;
    return data;
}

bool fm_dlist_remove_node(FmDList *list, FmDListNode *node, FmListFreeFn free_fn) {
    if (!list || !node) return false;
    if (node->prev) node->prev->next = node->next;
    else list->head = node->next;
    if (node->next) node->next->prev = node->prev;
    else list->tail = node->prev;
    if (free_fn) free_fn(node->data);
    fm_free((void **)&node);
    list->count--;
    return true;
}

void fm_dlist_traverse(FmDList *list, FmListVisitFn visit, void *ctx) {
    if (!list || !visit) return;
    for (FmDListNode *cur = list->head; cur; cur = cur->next) {
        visit(cur->data, ctx);
    }
}

void fm_dlist_destroy(FmDList *list, FmListFreeFn free_fn) {
    if (!list) return;
    FmDListNode *cur = list->head;
    while (cur) {
        FmDListNode *nxt = cur->next;
        if (free_fn) free_fn(cur->data);
        fm_free((void **)&cur);
        cur = nxt;
    }
    list->head = list->tail = NULL;
    list->count = 0;
}
