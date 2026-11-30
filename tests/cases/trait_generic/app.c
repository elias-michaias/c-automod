#define module app
#define import (vec, Into)
#include "mod.h"
int app_run(void) {
    vec(int) a = {{0}, 3};
    vec(float) b = {{0}, 4};
    return $(Into(int).into, &a) + (int)$(Into(float).into, &b);
}
