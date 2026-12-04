#define module app
#define import (vec)
#include "mod.h"

int dispatch_run(void) {
    struct vec(int) a = {{0}, 0};
    struct vec(double) b = {{0}, 0};
    int n = 0;
    n += vec_push_(&a, 1);
    n += vec_push_(&b, 1.5);
    n += vec_size_(&a);
    n += vec_size_(&b);
    n += vec_scale(int, float)(2, &a, 0.0f);
    n += vec_scale(double, float)(3, &b, 0.0f);
    n += vec_scale(double, float)(0, &b, 0.0f);
    n += vec_total_(a);
    n += vec_total_(b);
    return n;
}
