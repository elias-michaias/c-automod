#define module app
#define import (vec)
#include "mod.h"
int app_run(void) {
    vec(int) v = vec_new(int)();
    return vec_len_int(&v) + 5;
}
