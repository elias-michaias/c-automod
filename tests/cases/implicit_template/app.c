#define module app
#define import (option, CPtr, pair)
#include "mod.h"
#include <stdio.h>

int main(void) {
    option(int) o = option_some(int)(21);
    CPtr(int) p = &o.some;
    pair(int) q = {3, 4};
    printf("%d %d %d\n", o.some, *p, pair_sum(int)(&q));
    return 0;
}
