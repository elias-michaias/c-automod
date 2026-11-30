#define module app
#define import (vec)
#include "mod.h"

int app_run(void) {
    vec(int) a = {{0}, 3};
    return $(Measurable.get_length, &a);
}
