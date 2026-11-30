#define module run
#define import (app, IntSet)
#include "mod.h"
#include <stdio.h>
int main(void) {
    IntSet_t s = 0;
    IntSet_insert(&s, 5);
    printf("%d %d\n", app_run(), IntSet_size(&s));
    return 0;
}
