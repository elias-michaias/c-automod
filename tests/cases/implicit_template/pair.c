#define module pair
#include "mod.h"

// -- private
#define T int

typedef struct pair(T) { T a, b; } pair(T);

T pair_sum(T)(const pair(T) *p) {
    return p->a + p->b;
}
