#define module app
#define import (vec, Set, IntOrd)
#include "mod.h"
#define IntSet Set(IntOrd)
int app_run(void) {
    vec(int) a = {{0}, 0};
    IntSet_t s = 0;
    IntSet_insert(&s, 3);
    vec_int_push(&a, 1);
    return vec_int_size(&a) + IntSet_size(&s);
}
