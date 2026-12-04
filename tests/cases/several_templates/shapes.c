#define module shapes
#include "mod.h"

// -- private
#define T int

// -- private
#define U int

struct option(T) {
    int tag;
    T some;
};

struct option(T) option_some(T)(T v) {
    struct option(T) o;
    o.tag = 1;
    o.some = v;
    return o;
}

struct pair(T) {
    T a, b;
};

typedef struct pair(T) pair(T);

T pair_sum(T)(const pair(T) *p) {
    return p->a + p->b;
}

typedef const U *CPtr(U);
