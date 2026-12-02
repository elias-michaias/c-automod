#define module app
#define import (vec)
#include "mod.h"

int app_run(void) {
    struct vec(int) a = {{0}, 1};
    struct vec(int) b = {{0}, 2};
    struct vec(double) c = {{0}, 5};
    return vec_join_(&a, &b) + vec_join_(&c, &c);
}
