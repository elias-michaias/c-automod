#define module app
#define import (Bag, vec)
#define VecBag Bag(vec)
#include "mod.h"
#include <stdio.h>

int main(void) {
    printf("%d\n", VecBag_total());
    return 0;
}
