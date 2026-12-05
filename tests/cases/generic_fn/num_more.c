#define module num
#define import (seq)
#include "mod.h"

// -- private
typedef int T;

/* another file of the module: it calls num.c's generic functions, and has one of its own */
int num_more_top(void) {
    seq s = {2, {0}};
    return max3(int)(4, 8, 6) + len_of(seq)(&s) + (int)sum3(long)(1, 2, 3);
}

T sum3(T)(T a, T b, T c) { return a + b + c; }
