#define module Pairs, (A: Monoid, B: Monoid): Monoid
#include "mod.h"

/* the product of two monoids is a monoid: each part is folded by its own */
struct t {
    A_t first;
    B_t second;
};

t empty(void) {
    t p;
    p.first = A_empty();
    p.second = B_empty();
    return p;
}

t append(t a, t b) {
    t p;
    p.first = A_append(a.first, b.first);
    p.second = B_append(a.second, b.second);
    return p;
}
