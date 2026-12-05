#define module vec
#include "mod.h"

// -- private
#define T int
// -- private
typedef int U;

// -- private
#define SAME(x, type) _Generic((x), type: 1, default: 0)

struct vec(T) { T items[8]; int len; };

int vec_push(T)(vec(T) *v, T x) {
    if (v->len == 8)
        return 0;
    v->items[v->len++] = x;
    return 1;
}

/* a member of vec(T) whose name doesn't start with vec */
T first_or(T)(const vec(T) *v, T d) { return v->len ? v->items[0] : d; }

/* generic functions of the module that have nothing to do with vec(T): a call makes no vec instance, whatever the
 * parameter is called */
U ident(U)(U x) { return x; }

T twice(T)(T x) { return x + x; }

/* an ordinary function of the module: it uses the template and the generic functions with concrete types, and stays
 * one function */
int vec_total(void) {
    vec(int) v = {{0}, 0};
    vec(double) w = {{0}, 0};
    _Static_assert(SAME(first_or(double)(&w, 0), double), "first_or(double) returns double in vec's own file");
    _Static_assert(SAME(v.items[0], int), "vec(int) holds ints in vec's own file");
    vec_push(int)(&v, 2);
    vec_push(double)(&w, 0.5);
    return v.len + ident(int)(5) + first_or(int)(&v, 0) + (int)(2 * first_or(double)(&w, 0));
}
