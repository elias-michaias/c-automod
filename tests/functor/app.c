#define module app
#define import (Set, IntOrd)
#include "mod.h"
#define IntSet Set(IntOrd)
int app_run(void) {
    IntSet_t s = 0;
    IntSet_insert(&s, 3);
    IntSet_insert(&s, 1);
    IntSet_insert(&s, 3);
    return IntSet_size(&s);
}
