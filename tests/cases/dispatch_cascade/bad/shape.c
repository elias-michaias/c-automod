#define module shape
#define import (vec)
#include "mod.h"

int shape_bad(void) {
    struct vec(int) a = {{0}, 0};
    return vec_join_(&a, 3);
}
