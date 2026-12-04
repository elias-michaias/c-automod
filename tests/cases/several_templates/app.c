#define module app
#define import (shapes)
#include "mod.h"
#include <stdio.h>

int main(void) {
    option(int) o = option_some(int)(21);
    pair(int) q = {3, 4};
    CPtr(int) p = &o.some;
    printf("%d %d %d\n", o.some, pair_sum(int)(&q), *p);
    return 0;
}
