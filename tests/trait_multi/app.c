#define module app
#define import (box, Conv)
#include "mod.h"
int app_run(void) {
    box(int, float) b = {7};
    box(float, int) c = {2.5f};
    return (int)$(Conv(int, float).convert, &b) * 10 + (int)$(Conv(float, int).convert, &c);
}
