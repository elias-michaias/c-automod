#define module app
#define import (data, vec, stats)
#include "mod.h"
int app_run(int *out) {
    __auto_type v = load_numbers();
    out[0] = vec_sum_(&v);
    out[1] = stats_first_or_(&v, -1);
    return 2;
}
