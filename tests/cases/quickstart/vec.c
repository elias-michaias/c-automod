/* vec.c */
#define module vec
#include "mod.h"
#include <stdlib.h>

// -- private
typedef int T;   /* for the editor only: every instance replaces T */
#define template vec, (T: type)

struct vec(T) { T *items; int len, cap; };

int vec_push(T)(vec(T) *v, T x) {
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
