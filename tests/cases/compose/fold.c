#define module Fold, (M: Monoid)
#include "mod.h"

/* the fold of xs under the argument's monoid: the empty element, then each element appended in order */
M_t Fold_of(const M_t *xs, int n) {
    M_t acc = M_empty();
    int i;
    for (i = 0; i < n; i++)
        acc = M_append(acc, xs[i]);
    return acc;
}
