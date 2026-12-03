#define module app
#define import (vec)
#include "mod.h"

int app_run(void) {
    vec(int) a = {{0}, 0};
    vec(cstr) b = {{0}, 0};
    vec_push_int(&a, 1);
    vec_push_int(&a, 2);
    vec_push_cstr(&b, "x");
    return vec_size_int(&a) + vec_size_cstr(&b);
}
