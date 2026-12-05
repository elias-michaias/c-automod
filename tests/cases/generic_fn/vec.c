#define module vec
#include "mod.h"

// -- private
typedef int T;
// -- private
typedef int U;

struct vec(T) { T items[8]; int len; };

int vec_push(T)(vec(T) *v, T x) {
    if (v->len == 8)
        return 0;
    v->items[v->len++] = x;
    return 1;
}

/* a member of vec(T) whose name doesn't start with vec */
T first_or(T)(const vec(T) *v, T d) { return v->len ? v->items[0] : d; }

/* a generic function of the module that has nothing to do with vec(T) */
U ident(U)(U x) { return x; }

/* an ordinary function of the module: it uses the template and the generic functions with concrete types, and stays
 * one function */
int vec_total(void) {
    vec(int) v = {{0}, 0};
    vec_push(int)(&v, 2);
    return v.len + ident(int)(5) + first_or(int)(&v, 0);
}
