#define module trio
#include "mod.h"
#define template trio, (T: type, U: type, V: type)
#define T int
#define U float
#define V long
// -- private end

struct trio(T, U, V) { T a; U b; V c; };

struct trio(T, U, V) trio_make(T, U, V)(T a, U b, V c) {
    struct trio(T, U, V) t = {a, b, c};
    return t;
}

/* three owner parameters and an own one: a callback over all three, its result W */
W trio_pick(T, U, V, W)(const struct trio(T, U, V) *t, W (*f)(T, U, V)) {
    return f(t->a, t->b, t->c);
}
