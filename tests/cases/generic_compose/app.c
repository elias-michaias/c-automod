#define module app
#define import (vec, option, stats)
#include "mod.h"

static int square(int x) { return x * x; }
static float to_float(int x) { return x / 2.0f; }

int app_run(int *out) {
    int xs[4] = {5, 2, 9, 4};
    __auto_type v = vec_from_(xs, 4);
    __auto_type f = vec_first_(&v);
    __auto_type sq = vec_map_(&v, square);
    __auto_type h = vec_map_(&v, to_float);
    __auto_type g = option_map_(&f, square);
    out[0] = option_unwrap_or_(&f, -1);
    out[1] = vec_sum_(&v);
    out[2] = vec_sum_(&sq);
    out[3] = (int)(vec_sum_(&h) * 2);
    out[4] = option_unwrap_or_(&g, -1);
    out[5] = (int)(stats_mean_(&v) * 4);
    out[6] = stats_first_or_(&v, -1);
    return 7;
}
