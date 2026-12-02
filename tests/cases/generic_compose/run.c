#define module run
#define import (app)
#include "mod.h"
#include <stdio.h>

int main(void) {
    int out[16], i, n;
    n = app_run(out);
    for (i = 0; i < n; i++)
        printf("%d%c", out[i], i + 1 < n ? ' ' : '\n');
    return 0;
}
