#define module wrap
#define import (vec, option)
#include "mod.h"
#include "types.h" // IWYU pragma: keep
#define template wrap, (T: type)
#define T int
// -- private end

/* a type that holds a vec(T) and an option(T) by value: two instances it needs complete */
struct wrap(T) { struct vec(T) items; struct option(T) first; };

struct wrap(T) wrap_of(T)(T x) {
    struct wrap(T) w;
    w.items.len = 0;
    vec_push(T)(&w.items, x);
    w.first = option_some(T)(x);
    return w;
}

int wrap_count(T)(const struct wrap(T) *w) { return vec_size(T)(&w->items); }
