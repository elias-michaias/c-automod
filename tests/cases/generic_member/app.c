#define module app
#define import (box)
#include "mod.h"
int app_run(void) {
    box(int) b = {7};
    box(float) f = {2.5f};
    return box_get(int)(&b) + (int)box_get(float)(&f);
}
