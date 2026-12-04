#define module bad
#define import (option)
#include "mod.h"

static int twice(int x) { return 2 * x; }

int bad_run(void) {
    int n = 3;
    option(int) b = option_map_(&n, twice);
    return b.value;
}
