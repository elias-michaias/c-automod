/* odd.c */
#define module odd
#define import (even)
#include "mod.h"

int is_odd(int n) { return n == 0 ? 0 : is_even(n - 1); }

/* steps is defined below the function that calls it */
int odd_steps(int n) { return is_odd(n) ? steps(n) : -1; }

int steps(int n) { return n <= 0 ? 0 : 1 + steps(n - 1); }
