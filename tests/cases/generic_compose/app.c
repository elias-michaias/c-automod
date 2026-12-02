#define module app
#define import (vec, option, stats)
#include "mod.h"
#include <stdio.h>

static int twice(int x) { return 2 * x; }
static double half_d(int x) { return x / 2.0; }

int app_run(int *out) {
    struct vec(int) v = {0, 0, 0};
    struct option(int) f, d;
    struct vec(int) doubled;
    struct vec(double) halves;
    int i, xs[4] = {5, 2, 9, 4};
    for (i = 0; i < 4; i++)
        vec_push(int)(&v, xs[i]);
    out[0] = vec_sum_(&v);                          /* 20 */
    f = vec_first_(&v);
    out[1] = option_unwrap_or_(&f, -1);             /* 5 */
    out[2] = stats_first_or(int)(&v, -1);           /* 5: the explicit call makes the instance */
    out[7] = stats_first_or_(&v, -1);               /* 5: then dispatch infers int */
    d = option_map_(&f, twice);
    out[3] = option_unwrap_or_(&d, -1);             /* 10 */
    doubled = vec_map(int, int)(&v, twice);
    out[4] = vec_sum_(&doubled);                    /* 40 */
    halves = vec_map(int, double)(&v, half_d);
    out[5] = (int)(stats_mean(int)(&v) * 4);        /* mean 5.0, times 4: 20 */
    out[8] = (int)(stats_mean_(&v) * 4);            /* 20 */
    out[6] = (int)(vec_sum_(&halves) * 2);          /* 20 halved to 10.0, times 2: 20 */
    return 9;
}
