#define module app
#define import (vec)
#include "mod.h"
#include <stdio.h>
int main(void) {
    vec_box(int) b = {5};
    printf("%d\n", b.item);
    return 0;
}
