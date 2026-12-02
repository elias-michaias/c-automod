#define module pick
#define import (option)
#include "mod.h"
#define template pick, (T: type)
#define T int
// -- private end

/* the body dispatches on its own argument: option_some_ needs an option of T, which nothing else names */
int pick_has(T)(T x) {
    (void)option_some_(x);
    return 1;
}
