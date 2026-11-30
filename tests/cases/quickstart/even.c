/* even.c */
#define module even
#define import (odd)
#include "mod.h"

int is_even(int n) { return n == 0 ? 1 : is_odd(n - 1); }
