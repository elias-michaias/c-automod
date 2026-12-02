#define module vec
#include "mod.h"
#define template vec, (T: type)
#define T int
// -- private end

struct vec(T) { T items[16]; int len; };

/* the basics: a function of T alone */
int vec_push(T)(struct vec(T) *v, T x) {
    if (v->len == 16)
        return 0;
    v->items[v->len++] = x;
    return 1;
}

int vec_size(T)(const struct vec(T) *v) { return v->len; }

T vec_get(T)(const struct vec(T) *v, int i) { return v->items[i]; }

/* recursion: the sum of the items from i on, by a call to this same instance */
T vec_sum_from(T)(const struct vec(T) *v, int i) {
    if (i >= v->len)
        return 0;
    return v->items[i] + vec_sum_from(T)(v, i + 1);
}

/* a generic function calling other generic functions */
T vec_sum(T)(const struct vec(T) *v) { return vec_sum_from(T)(v, 0); }

/* a callback taking T to produce U: the result is another instance, vec(U) */
struct vec(U) vec_map(T, U)(const struct vec(T) *v, U (*f)(T)) {
    struct vec(U) r = {{0}, 0};
    int i;
    for (i = 0; i < v->len; i++)
        r.items[i] = f(v->items[i]);
    r.len = v->len;
    return r;
}

/* a fold with a callback over T and a U accumulator */
U vec_fold(T, U)(const struct vec(T) *v, U acc, U (*f)(U, T)) {
    int i;
    for (i = 0; i < v->len; i++)
        acc = f(acc, v->items[i]);
    return acc;
}

/* a recursive fold: the same instance of the same function, with the own type U carried along */
U vec_fold_from(T, U)(const struct vec(T) *v, int i, U acc, U (*f)(U, T)) {
    if (i >= v->len)
        return acc;
    return vec_fold_from(T, U)(v, i + 1, f(acc, v->items[i]), f);
}

/* a parametric type from a shape (a T vector) and a raw U: a vec(U) of the same length, all x */
struct vec(U) vec_fill(T, U)(const struct vec(T) *like, U x) {
    struct vec(U) r = {{0}, 0};
    int i;
    for (i = 0; i < like->len; i++)
        r.items[i] = x;
    r.len = like->len;
    return r;
}
