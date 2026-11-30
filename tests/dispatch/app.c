#define module app
#define import (vec)
#include "mod.h"

int dispatch_run(void) {
    struct vec(int) a = {{0}, 0};
    struct vec(cstr) b = {{0}, 0};
    int n = 0;
    n += vec_push(&a, 1);
    n += vec_push(&b, "x");
    n += vec_size(&a);
    n += vec_size(&b);
    return n;
}
