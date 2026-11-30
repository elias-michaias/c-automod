/* main.c */
#define module app
#define import (sets, even, vec, odd)
#include "mod.h"
#include <stdio.h>

int main(void) {
    vec(int) nums = {0};
    vec(double) reals = {0};
    vec_push(&nums, 3);       /* picks vec_int_push */
    vec_push(&nums, 4);
    vec_push(&reals, 2.5);    /* picks vec_double_push */

    printf("%d %d %d\n", is_even(10), is_odd(7), odd_steps(7));
    printf("%d ints, %d doubles, first %d\n", nums.len, reals.len, nums.items[0]);
    printf("%d distinct\n", count_distinct());
    return 0;
}
