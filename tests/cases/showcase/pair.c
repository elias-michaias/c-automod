#define module pair
#include "mod.h"
#define template pair, (T: type, U: type)
#define T int
#define U float
// -- private end

struct pair(T, U) { T first; U second; };

struct pair(T, U) pair_make(T, U)(T a, U b) {
    struct pair(T, U) p = {a, b};
    return p;
}

T pair_first(T, U)(const struct pair(T, U) *p) { return p->first; }

/* two parameters, and the result is the other instance of the same template. Each instance's swap returns the
 * other's struct, so the header defines every struct before any function body */
struct pair(U, T) pair_swap(T, U)(struct pair(T, U) p) {
    struct pair(U, T) r = {p.second, p.first};
    return r;
}

/* a callback over the second member: the result is the other instance, pair(T, V) */
struct pair(T, V) pair_remap(T, U, V)(struct pair(T, U) p, V (*f)(U)) {
    struct pair(T, V) r = {p.first, f(p.second)};
    return r;
}
