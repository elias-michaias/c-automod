#define module bad
#define import (vec)
#include "mod.h"

int bad_mixed(void) {
    struct vec(int) a = {{0}, 0};
    struct vec(double) c = {{0}, 0};
    return vec_join_(&a, &c);
}
