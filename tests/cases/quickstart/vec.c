/* vec.c */
#define template vec, (T: type)
#include "mod.h"
#include <stdlib.h>

// -- private
#define T int   /* for the editor only: every instance replaces T */

struct vec(T) { T *items; int len, cap; };

int vec_push(struct vec(T) *v, T x) {
    if (v->len == v->cap) {
        int cap = v->cap ? 2 * v->cap : 4;
        T *items = realloc(v->items, cap * sizeof *items);
        if (!items)
            return 0;
        v->items = items;
        v->cap = cap;
    }
    v->items[v->len++] = x;
    return 1;
}
