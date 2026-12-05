/* main.c */
#define module app
#define import (sets, even, num, vec, odd)
#include "mod.h"
#include <stdio.h>

int main(void) {
    vec(int) nums = {0};
    vec(double) reals = {0};
    vec_push(int)(&nums, 3);    /* vec_push_int */
    vec_push(int)(&nums, 4);
    vec_push(double)(&reals, 2.5); /* vec_push_double */

    printf("%d %d %d\n", is_even(10), is_odd(7), odd_steps(7));
    printf("%d ints, %d doubles, largest %d\n", nums.len, reals.len,
           max_of(int)(nums.items[0], nums.items[1]));  /* max_of_int */
    printf("%d distinct\n", count_distinct());
    return 0;
}
