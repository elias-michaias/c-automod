#define module vec
#include "mod.h"
#include "types.h" // IWYU pragma: keep
#define template vec, (T: type)
#define T int
// -- private end

struct vec(T) { T items[8]; int len; };

int vec_push(T)(struct vec(T) *v, T x) {
    if (v->len == 8)
        return 0;
    v->items[v->len++] = x;
    return 1;
}

int vec_size(T)(const struct vec(T) *v) { return v->len; }

T vec_get(T)(const struct vec(T) *v, int i) { return v->items[i]; }
