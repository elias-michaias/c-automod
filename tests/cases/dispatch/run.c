#define module run
#define import (app)
#include "mod.h"
#include <stdio.h>

int main(void) {
    printf("%d\n", dispatch_run());
    return 0;
}
