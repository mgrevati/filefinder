#include "dsa_stack.h"
#include "utils.h"

void fm_stack_init(FmStack *stack) {
    if (!stack) return;
    stack->top = NULL;
    stack->count = 0;
}

bool fm_stack_push(FmStack *stack, void *data) {
    if (!stack) return false;
    FmStackNode *node = (FmStackNode *)fm_malloc(sizeof(FmStackNode));
    if (!node) return false;
    node->data = data;
    node->next = stack->top;
    stack->top = node;
    stack->count++;
    return true;
}

void *fm_stack_pop(FmStack *stack) {
    if (!stack || !stack->top) return NULL;
    FmStackNode *node = stack->top;
    void *data = node->data;
    stack->top = node->next;
    fm_free((void **)&node);
    stack->count--;
    return data;
}

void *fm_stack_peek(const FmStack *stack) {
    if (!stack || !stack->top) return NULL;
    return stack->top->data;
}

bool fm_stack_is_empty(const FmStack *stack) {
    return !stack || stack->count == 0;
}

size_t fm_stack_size(const FmStack *stack) {
    return stack ? stack->count : 0;
}

void fm_stack_clear(FmStack *stack, FmStackFreeFn free_fn) {
    if (!stack) return;
    while (stack->top) {
        void *item = fm_stack_pop(stack);
        if (free_fn && item) free_fn(item);
    }
}

void fm_stack_destroy(FmStack *stack, FmStackFreeFn free_fn) {
    fm_stack_clear(stack, free_fn);
}
