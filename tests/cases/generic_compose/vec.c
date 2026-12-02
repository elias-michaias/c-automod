#define module vec
#define import (option)
#include "mod.h"
#include <stdlib.h>
#define template vec, (T: type)
#define T int
// -- private end

struct vec(T) { T *items; int len, cap; };

void vec_push(T)(struct vec(T) *v, T x) {
    if (v->len == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 4;
        v->items = realloc(v->items, v->cap * sizeof *v->items);
    }
    v->items[v->len++] = x;
}

T vec_get(T)(const struct vec(T) *v, int i) { return v->items[i]; }

/* the first element as an option: the dispatch symbol option_some_ takes T from the element */
struct option(T) vec_first(T)(const struct vec(T) *v) {
    if (v->len == 0)
        return option_none(T)();
    return option_some_(v->items[0]);
}

/* a sum over the elements, each read through the dispatch symbol vec_get_, which takes T from the vector */
T vec_sum(T)(const struct vec(T) *v) {
    T total = 0;
    int i;
    for (i = 0; i < v->len; i++)
        total += vec_get_(v, i);
    return total;
}

struct vec(U) vec_map(T, U)(const struct vec(T) *v, U (*f)(T)) {
    struct vec(U) r = {0, 0, 0};
    int i;
    for (i = 0; i < v->len; i++)
        vec_push(U)(&r, f(v->items[i]));
    return r;
}

/* a vector from a C array: T comes from the array's element type, through the dispatch symbol */
struct vec(T) vec_from(T)(const T *items, int n) {
    struct vec(T) v = {0, 0, 0};
    int i;
    for (i = 0; i < n; i++)
        vec_push(T)(&v, items[i]);
    return v;
}
