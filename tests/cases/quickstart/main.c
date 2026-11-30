#define module app
#define import (vec)
#include "mod.h"
#include <stdio.h>

int main(void) {
    vec(int) nums = {0};
    vec(double) reals = {0};
    vec_push(&nums, 3);
    vec_push(&nums, 4);
    vec_push(&reals, 2.5);
    printf("%d ints, %d doubles, first %d\n", nums.len, reals.len, nums.items[0]);
    return 0;
}
