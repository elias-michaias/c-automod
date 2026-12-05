#define module num
#define import (seq)
#include "mod.h"

// -- private
typedef int T;
// -- private
typedef int A;
// -- private
typedef int B;
// -- private
typedef seq S;

#define NUM_BASE 100
#define SAME(x, type) _Generic((x), type: 1, default: 0)

enum accum_kind { ACCUM_SUM, ACCUM_MAX };
struct accum { enum accum_kind kind; long total; };

/* an ordinary function, beside the generic ones */
int num_twice(int x) { return 2 * x; }

/* a generic function's name is free: no module prefix, no type's name */
T max_of(T)(T a, T b) { return a > b ? a : b; }

/* a prefixed one is just as generic, and calls another with its own parameter */
T num_clamp(T)(T x, T lo, T hi) { return max_of(T)(lo, x < hi ? x : hi); }

/* two parameters with names of their own: each function has its own list */
A first(A, B)(A a, B b) {
    (void)b;
    return a;
}

T max3(T)(T a, T b, T c) { return max_of(T)(max_of(T)(a, b), c); }

/* only a struct has .len: no call makes it for int, so it's never made for int */
int len_of(S)(const S *s) { return s->len; }

/* static: the copies are made as for any generic function */
static T sq(T)(T x) { return x * x; }

// -- private
T hidden_cube(T)(T x) { return x * sq(T)(x); }

/* a macro of the module, in a generic body */
T plus_base(T)(T x) { return x + NUM_BASE; }

/* a type of the module, in a generic body */
void accum_add(T)(struct accum *a, T x) {
    if (a->kind == ACCUM_SUM)
        a->total += (long)x;
    else if ((long)x > a->total)
        a->total = (long)x;
}

/* a prototype, defined at the end of the file */
T twice_later(T)(T x);

T quad(T)(T x) { return twice_later(T)(twice_later(T)(x)); }

/* ordinary functions that call the generic ones, in the generic functions' own file */
int num_biggest(void) {
    _Static_assert(SAME(max_of(int)(1, 2), int), "max_of(int) returns int in its own file");
    _Static_assert(SAME(max_of(double)(1, 2), double), "max_of(double) returns double in its own file");
    return max_of(int)(3, 9) + (int)max_of(double)(0.5, 1.5);
}

int num_cubes(void) { return hidden_cube(int)(2) + (int)hidden_cube(long)(3); }

long num_accum(void) {
    struct accum a = {ACCUM_SUM, 0};
    accum_add(int)(&a, 2);
    accum_add(double)(&a, 3.0);
    return a.total;
}

T twice_later(T)(T x) { return x + x; }
