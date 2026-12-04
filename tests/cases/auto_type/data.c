#define module data
#define import (vec)
#include "mod.h"
struct vec(int) load_numbers(void) {
    struct vec(int) v = {0, 0, 0};
    int i;
    for (i = 1; i <= 4; i++)
        vec_push(int)(&v, i * 3);
    return v;
}
