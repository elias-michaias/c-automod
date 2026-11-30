#define module run
#define import (app)
#include "mod.h"
#include <stdio.h>

int main(void) {
    printf("%d\n", app_run());
    return 0;
}
