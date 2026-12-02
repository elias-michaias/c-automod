#define module list
#define import (option)
#include "mod.h"
#include <stdlib.h>
#define template list, (T: type)
#define T int
// -- private end

/* a singly linked list: each node holds a value and the rest of the list */
struct list(T) { T val; struct list(T) *next; };

struct list(T) *list_cons(T)(T v, struct list(T) *rest) {
    struct list(T) *n = malloc(sizeof *n);
    n->val = v;
    n->next = rest;
    return n;
}

int list_len(T)(const struct list(T) *l) { return l ? 1 + list_len(T)(l->next) : 0; }

/* the first value the predicate accepts, found by recursion: Some, or None at the end */
struct option(T) list_find(T)(const struct list(T) *l, int (*pred)(T)) {
    if (!l)
        return option_none(T)();
    if (pred(l->val))
        return option_some(T)(l->val);
    return list_find(T)(l->next, pred);
}
