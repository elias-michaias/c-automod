#define module app
#define import (num, vec, seq)
#include "mod.h"
#include <stdio.h>

#define SAME(x, type) _Generic((x), type: 1, default: 0)

int main(void) {
    vec(int) v = {{0}, 0};
    vec(double) w = {{0}, 0};
    seq s = {3, {0}};
    _Static_assert(SAME(max_of(int)(1, 2), int), "max_of(int) returns int");
    _Static_assert(SAME(max_of(double)(1, 2), double), "max_of(double) returns double");
    _Static_assert(SAME(first(char, double)('a', 2.0), char), "first(char, double) returns char");
    _Static_assert(SAME(first(double, char)(2.0, 'a'), double), "first(double, char) returns double");
    _Static_assert(SAME(ident(long)(1), long), "ident(long) returns long");
    _Static_assert(SAME(sum3(float)(1, 2, 3), float), "sum3(float) returns float");
    vec_push(int)(&v, 7);
    vec_push(double)(&w, 2.5);
    printf("%d %g %d %d\n", max_of(int)(3, 4), max_of(double)(2.5, 1.0), num_clamp(int)(15, 0, 10), num_twice(5));
    printf("%c %g %d %ld\n", first(char, double)('q', 1.0), first(double, char)(4.5, 'z'), max3(int)(1, 9, 5),
           max3(long)(7, 2, 3));
    printf("%d %d %d %d %ld\n", len_of(seq)(&s), num_biggest(), num_cubes(), num_more_top(), num_accum());
    printf("%d %g %d %g %d\n", first_or(int)(&v, -1), first_or(double)(&w, -1), ident(int)(11), ident(double)(0.25),
           plus_base(int)(1));
    printf("%g %d %ld %d %ld\n", sum3(float)(1.5f, 2, 3), quad(int)(3), num_plain_max(), vec_total(), twice(long)(21));
    return 0;
}
