#define module vec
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

/* a callback from T to U: the template's function over its own type argument */
struct vec(U) vec_map(T, U)(const struct vec(T) *v, U (*f)(T)) {
    struct vec(U) r = {0, 0, 0};
    int i;
    for (i = 0; i < v->len; i++)
        vec_push(U)(&r, f(v->items[i]));
    return r;
}
