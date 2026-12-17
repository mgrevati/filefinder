#ifndef FILEMIND_DSA_STACK_H
#define FILEMIND_DSA_STACK_H

#include <stdbool.h>
#include <stddef.h>

typedef void (*FmStackFreeFn)(void *item);

typedef struct FmStackNode {
    void               *data;
    struct FmStackNode *next;
} FmStackNode;

typedef struct {
    FmStackNode *top;
    size_t       count;
} FmStack;

void   fm_stack_init(FmStack *stack);
bool   fm_stack_push(FmStack *stack, void *data);
void  *fm_stack_pop(FmStack *stack);
void  *fm_stack_peek(const FmStack *stack);
bool   fm_stack_is_empty(const FmStack *stack);
size_t fm_stack_size(const FmStack *stack);
void   fm_stack_clear(FmStack *stack, FmStackFreeFn free_fn);
void   fm_stack_destroy(FmStack *stack, FmStackFreeFn free_fn);

#endif /* FILEMIND_DSA_STACK_H */
