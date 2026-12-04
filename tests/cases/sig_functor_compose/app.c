#define module app
#define import (Index, hashmap, assoc)
#define HashIdx Index(hashmap)
#define AssocIdx Index(assoc)
#include "mod.h"
#include <stdio.h>

int main(void) {
    printf("%d\n", HashIdx_total() * 10 + AssocIdx_total());
    return 0;
}
