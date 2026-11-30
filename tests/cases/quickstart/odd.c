/* odd.c */
#define module odd
#define import (even)
#include "mod.h"

int is_odd(int n) { return n == 0 ? 0 : is_even(n - 1); }
