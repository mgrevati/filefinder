#include "dsa_avl.h"
#include "utils.h"

static int avl_height(const FmAVLNode *n) {
    return n ? n->height : 0;
}

static int avl_max(int a, int b) {
    return a > b ? a : b;
}

static int avl_balance(const FmAVLNode *n) {
    return n ? (avl_height(n->left) - avl_height(n->right)) : 0;
}

static FmAVLNode *avl_rotate_right(FmAVLNode *y) {
    FmAVLNode *x = y->left;
    FmAVLNode *t2 = x->right;
    x->right = y;
    y->left = t2;
    y->height = avl_max(avl_height(y->left), avl_height(y->right)) + 1;
    x->height = avl_max(avl_height(x->left), avl_height(x->right)) + 1;
    return x;
}

static FmAVLNode *avl_rotate_left(FmAVLNode *x) {
    FmAVLNode *y = x->right;
    FmAVLNode *t2 = y->left;
    y->left = x;
    x->right = t2;
    x->height = avl_max(avl_height(x->left), avl_height(x->right)) + 1;
    y->height = avl_max(avl_height(y->left), avl_height(y->right)) + 1;
    return y;
}

static FmAVLNode *avl_insert_rec(FmAVLTree *tree, FmAVLNode *node, int64_t key, void *data, bool *inserted) {
    if (!node) {
        FmAVLNode *n = (FmAVLNode *)fm_calloc(1, sizeof(FmAVLNode));
        if (!n) return NULL;
        n->key = key;
        n->data = data;
        n->height = 1;
        *inserted = true;
        return n;
    }

    if (key < node->key) {
        node->left = avl_insert_rec(tree, node->left, key, data, inserted);
    } else if (key > node->key) {
        node->right = avl_insert_rec(tree, node->right, key, data, inserted);
    } else {
        if (tree->free_fn && node->data && node->data != data) {
            tree->free_fn(node->data);
        }
        node->data = data;
        return node;
    }

    node->height = 1 + avl_max(avl_height(node->left), avl_height(node->right));
    int bal = avl_balance(node);

    if (bal > 1 && key < node->left->key) return avl_rotate_right(node);
    if (bal < -1 && key > node->right->key) return avl_rotate_left(node);
    if (bal > 1 && key > node->left->key) {
        node->left = avl_rotate_left(node->left);
        return avl_rotate_right(node);
    }
    if (bal < -1 && key < node->right->key) {
        node->right = avl_rotate_right(node->right);
        return avl_rotate_left(node);
    }
    return node;
}

static FmAVLNode *avl_min_node(FmAVLNode *node) {
    FmAVLNode *cur = node;
    while (cur && cur->left) cur = cur->left;
    return cur;
}

static FmAVLNode *avl_delete_rec(FmAVLTree *tree, FmAVLNode *root, int64_t key, bool *deleted) {
    if (!root) return NULL;

    if (key < root->key) {
        root->left = avl_delete_rec(tree, root->left, key, deleted);
    } else if (key > root->key) {
        root->right = avl_delete_rec(tree, root->right, key, deleted);
    } else {
        *deleted = true;
        if (!root->left || !root->right) {
            FmAVLNode *temp = root->left ? root->left : root->right;
            if (tree->free_fn && root->data) tree->free_fn(root->data);
            fm_free((void **)&root);
            return temp;
        } else {
            FmAVLNode *succ = avl_min_node(root->right);
            if (tree->free_fn && root->data) tree->free_fn(root->data);
            root->key = succ->key;
            root->data = succ->data;
            succ->data = NULL; /* Ownership moved */
            bool dummy = false;
            FmAVLFreeFn saved = tree->free_fn;
            tree->free_fn = NULL;
            root->right = avl_delete_rec(tree, root->right, succ->key, &dummy);
            tree->free_fn = saved;
        }
    }

    root->height = 1 + avl_max(avl_height(root->left), avl_height(root->right));
    int bal = avl_balance(root);

    if (bal > 1 && avl_balance(root->left) >= 0) return avl_rotate_right(root);
    if (bal > 1 && avl_balance(root->left) < 0) {
        root->left = avl_rotate_left(root->left);
        return avl_rotate_right(root);
    }
    if (bal < -1 && avl_balance(root->right) <= 0) return avl_rotate_left(root);
    if (bal < -1 && avl_balance(root->right) > 0) {
        root->right = avl_rotate_right(root->right);
        return avl_rotate_left(root);
    }
    return root;
}

void fm_avl_init(FmAVLTree *tree, FmAVLFreeFn free_fn) {
    if (!tree) return;
    tree->root = NULL;
    tree->count = 0;
    tree->free_fn = free_fn;
}

bool fm_avl_insert(FmAVLTree *tree, int64_t key, void *data) {
    if (!tree) return false;
    bool inserted = false;
    tree->root = avl_insert_rec(tree, tree->root, key, data, &inserted);
    if (inserted) tree->count++;
    return tree->root != NULL;
}

void *fm_avl_search(const FmAVLTree *tree, int64_t key) {
    if (!tree) return NULL;
    const FmAVLNode *cur = tree->root;
    while (cur) {
        if (key < cur->key) cur = cur->left;
        else if (key > cur->key) cur = cur->right;
        else return cur->data;
    }
    return NULL;
}

bool fm_avl_delete(FmAVLTree *tree, int64_t key) {
    if (!tree) return false;
    bool deleted = false;
    tree->root = avl_delete_rec(tree, tree->root, key, &deleted);
    if (deleted && tree->count > 0) tree->count--;
    return deleted;
}

static void avl_inorder_rec(const FmAVLNode *node, FmAVLVisitFn visit, void *ctx) {
    if (!node) return;
    avl_inorder_rec(node->left, visit, ctx);
    visit(node->key, node->data, ctx);
    avl_inorder_rec(node->right, visit, ctx);
}

void fm_avl_inorder(const FmAVLTree *tree, FmAVLVisitFn visit, void *ctx) {
    if (!tree || !visit) return;
    avl_inorder_rec(tree->root, visit, ctx);
}

static void avl_range_rec(const FmAVLNode *node, int64_t min_k, int64_t max_k, FmAVLVisitFn visit, void *ctx) {
    if (!node) return;
    if (node->key > min_k) avl_range_rec(node->left, min_k, max_k, visit, ctx);
    if (node->key >= min_k && node->key <= max_k) visit(node->key, node->data, ctx);
    if (node->key < max_k) avl_range_rec(node->right, min_k, max_k, visit, ctx);
}

void fm_avl_range_query(const FmAVLTree *tree, int64_t min_key, int64_t max_key,
                         FmAVLVisitFn visit, void *ctx) {
    if (!tree || !visit) return;
    avl_range_rec(tree->root, min_key, max_key, visit, ctx);
}

static void avl_destroy_rec(FmAVLNode *node, FmAVLFreeFn free_fn) {
    if (!node) return;
    avl_destroy_rec(node->left, free_fn);
    avl_destroy_rec(node->right, free_fn);
    if (free_fn && node->data) free_fn(node->data);
    fm_free((void **)&node);
}

void fm_avl_destroy(FmAVLTree *tree) {
    if (!tree) return;
    avl_destroy_rec(tree->root, tree->free_fn);
    tree->root = NULL;
    tree->count = 0;
}
