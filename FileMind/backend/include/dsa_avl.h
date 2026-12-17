#ifndef FILEMIND_DSA_AVL_H
#define FILEMIND_DSA_AVL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void (*FmAVLFreeFn)(void *data);
typedef void (*FmAVLVisitFn)(int64_t key, void *data, void *ctx);

typedef struct FmAVLNode {
    int64_t           key;
    void             *data;
    int               height;
    struct FmAVLNode *left;
    struct FmAVLNode *right;
} FmAVLNode;

typedef struct {
    FmAVLNode  *root;
    size_t      count;
    FmAVLFreeFn free_fn;
} FmAVLTree;

void  fm_avl_init(FmAVLTree *tree, FmAVLFreeFn free_fn);
bool  fm_avl_insert(FmAVLTree *tree, int64_t key, void *data);
void *fm_avl_search(const FmAVLTree *tree, int64_t key);
bool  fm_avl_delete(FmAVLTree *tree, int64_t key);
void  fm_avl_inorder(const FmAVLTree *tree, FmAVLVisitFn visit, void *ctx);
void  fm_avl_range_query(const FmAVLTree *tree, int64_t min_key, int64_t max_key,
                         FmAVLVisitFn visit, void *ctx);
void  fm_avl_destroy(FmAVLTree *tree);

#endif /* FILEMIND_DSA_AVL_H */
