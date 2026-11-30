#define module app
#define import (vec)
#include "mod.h"

int dispatch_run(void) {
    struct vec(int) a = {{0}, 0};
    struct vec(double) b = {{0}, 0};
    int n = 0;
    n += vec_push(&a, 1);
    n += vec_push(&b, 1.5);
    n += vec_size(&a);
    n += vec_size(&b);
    n += vec_scale(2, &a);
    n += vec_scale(3, &b);
    n += vec_total(a);
    n += vec_total(b);
    return n;
}
