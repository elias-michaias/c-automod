#define module app
#define import (vec, option, pair, trio)
#include "mod.h"

static int add_i(int a, int b) { return a + b; }
static float half_i(int x) { return x / 2.0f; }
static float addf(float a, float b) { return a + b; }
static double dsum3(int a, float b, long c) { return a + b + c; }
static long to_long(float x) { return (long)(x * 2); }

/* every generic call written with its explicit type arguments */
int app_explicit(int *r) {
    struct vec(int) v = {{0}, 0};
    struct vec(float) fv;
    struct vec(double) dv;
    struct option(int) o, none;
    struct option(float) mf;
    struct option(long) lo;
    struct pair(int, float) p;
    struct pair(int, long) sw;
    struct pair(float, int) sw2;
    struct trio(int, float, long) t;
    int i;
    for (i = 1; i <= 5; i++)
        vec_push(int)(&v, i);
    r[0] = vec_size(int)(&v);
    r[1] = vec_get(int)(&v, 2);
    r[2] = vec_sum(int)(&v);
    r[3] = vec_sum_from(int)(&v, 2);
    r[4] = vec_fold(int, int)(&v, 0, add_i);
    r[5] = vec_fold_from(int, int)(&v, 1, 100, add_i);
    fv = vec_map(int, float)(&v, half_i);
    r[6] = (int)(vec_fold(float, float)(&fv, 0.0f, addf) * 2);
    dv = vec_fill(int, double)(&v, 2.5);
    r[7] = (int)(vec_sum(double)(&dv) * 2);
    o = option_some(int)(7);
    r[8] = option_has(int)(&o);
    mf = option_map(int, float)(&o, half_i);
    r[9] = (int)(option_get_or(float)(&mf, 0.0f) * 2);
    none = option_none(int)();
    r[10] = option_get_or(int)(&none, 42);
    lo = option_from(int, long)(&none, 9L);
    r[11] = (int)option_get_or(long)(&lo, 0);
    p = pair_make(int, float)(3, 4.5f);
    sw = pair_remap(int, float, long)(p, to_long);
    r[12] = sw.first;
    r[13] = (int)sw.second;
    sw2 = pair_swap(int, float)(p);
    r[15] = (int)(sw2.first * 2);
    r[16] = sw2.second;
    t = trio_make(int, float, long)(1, 2.0f, 3L);
    r[14] = (int)trio_pick(int, float, long, double)(&t, dsum3);
    return 17;
}

#if !AUTOMOD_CONFIG_DISPATCH_OFF
/* the same, through the dispatch symbols: each call picks its instance from the argument types */
int app_dispatch(int *r) {
    struct vec(int) v = {{0}, 0};
    struct vec(float) fv;
    struct vec(double) dv;
    struct option(int) o, none;
    struct option(float) mf;
    struct option(long) lo;
    struct pair(int, float) p;
    struct pair(int, long) sw;
    struct pair(float, int) sw2;
    struct trio(int, float, long) t;
    int i;
    for (i = 1; i <= 5; i++)
        vec_push_(&v, i);
    r[0] = vec_size_(&v);
    r[1] = vec_get_(&v, 2);
    r[2] = vec_sum_(&v);
    r[3] = vec_sum_from_(&v, 2);
    r[4] = vec_fold_(&v, 0, add_i);
    r[5] = vec_fold_from_(&v, 1, 100, add_i);
    fv = vec_map_(&v, half_i);
    r[6] = (int)(vec_fold_(&fv, 0.0f, addf) * 2);
    dv = vec_fill_(&v, 2.5);
    r[7] = (int)(vec_sum_(&dv) * 2);
    o = option_some(int)(7);
    r[8] = option_has_(&o);
    mf = option_map_(&o, half_i);
    r[9] = (int)(option_get_or_(&mf, 0.0f) * 2);
    none = option_none(int)();
    r[10] = option_get_or_(&none, 42);
    lo = option_from_(&none, 9L);
    r[11] = (int)option_get_or_(&lo, 0);
    p = pair_make(int, float)(3, 4.5f);
    sw = pair_remap_(p, to_long);
    r[12] = sw.first;
    r[13] = (int)sw.second;
    sw2 = pair_swap_(p);
    r[15] = (int)(sw2.first * 2);
    r[16] = sw2.second;
    t = trio_make(int, float, long)(1, 2.0f, 3L);
    r[14] = (int)trio_pick_(&t, dsum3);
    return 17;
}
#endif
