#define module math
#define import (vec)
#include "module.h"

/* math_g is defined in math_b.c; same module, no import needed */
int math_f(void) {
    return math_g() + 1;
}
