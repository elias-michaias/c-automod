#define module Pairs, (A: Monoid, B: Monoid): Monoid
#include "mod.h"

/* the product of two monoids is a monoid: each part is folded by its own */
struct Pairs_t {
    A_t first;
    B_t second;
};

Pairs_t Pairs_empty(void) {
    Pairs_t p;
    p.first = A_empty();
    p.second = B_empty();
    return p;
}

Pairs_t Pairs_append(Pairs_t a, Pairs_t b) {
    Pairs_t p;
    p.first = A_append(a.first, b.first);
    p.second = B_append(a.second, b.second);
    return p;
}
