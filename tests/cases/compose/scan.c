#define module Scan, (M: Monoid)
#define import (vec)
#include "mod.h"

/* the running fold, as a template instance of the argument's type: vec(M_t) holds one prefix per element */
struct vec(M_t) Scan_prefix(const M_t *xs, int n) {
    struct vec(M_t) out = {0, 0, 0};
    M_t acc = M_empty();
    int i;
    for (i = 0; i < n; i++) {
        acc = M_append(acc, xs[i]);
        vec_push(M_t)(&out, acc);
    }
    return out;
}
