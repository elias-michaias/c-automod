#define module stack
#define import (node, option)
#include "mod.h"
#include "types.h" // IWYU pragma: keep
#include <stdlib.h>
#define template stack, (T: type)
#define T int
// -- private end

/* a stack holds the head of a node list: a pointer into another template's instance */
struct stack(T) { struct node(T) *top; int n; };

void stack_push(T)(struct stack(T) *s, T x) {
    s->top = node_cons(T)(x, s->top);
    s->n++;
}

struct option(T) stack_pop(T)(struct stack(T) *s) {
    struct option(T) o = {0, 0};
    if (s->top) {
        o.has = 1;
        o.value = s->top->val;
        s->top = s->top->next;
        s->n--;
    }
    return o;
}
