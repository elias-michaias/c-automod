#define module app
#define import (vec)
#include "mod.h"
int app_run(void) {
    vec(int) v = {{0}, 0};
    vec_int_push(&v, 3);
    return vec_int_len(&v) + vec_banner();
}
