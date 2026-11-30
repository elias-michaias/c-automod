/* sets.c */
#define module sets
#define import (Set, IntOrd)
#include "mod.h"

#define IntSet Set(IntOrd)

int count_distinct(void) {
    IntSet_t s = 0;
    IntSet_insert(&s, 3);
    IntSet_insert(&s, 1);
    IntSet_insert(&s, 3);
    int n = IntSet_size(&s);
    IntSet_clear(&s);
    return n;
}
