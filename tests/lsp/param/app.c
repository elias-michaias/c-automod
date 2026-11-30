#define module app
#define import (vec)
#include "mod.h"

int app_run(void) {
    vec(int) a = {{0}, 0};
    vec(cstr) b = {{0}, 0};
    vec_int_push(&a, 1);
    vec_int_push(&a, 2);
    vec_cstr_push(&b, "x");
    return vec_int_size(&a) + vec_cstr_size(&b);
}
