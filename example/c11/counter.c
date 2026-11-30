#define module counter
#include "module.h"

typedef unsigned int u32;

/* Public: stack-allocatable and opaque. Callers only see its size and alignment. */
struct Counter {
    union {
        char bytes[24];
        long long align_ll;
        double align_d;
        void *align_p;
    } opaque;
};

// -- private
struct Counter_ {
    long long total;
    int step;
    int count;
};

/* fails to compile if the private struct outgrows the public one */
extern char counter_fits[sizeof(struct Counter_) <= sizeof(struct Counter) ? 1 : -1];

static int clamp_step(u32 s) {
    return s < 1 ? 1 : (int)s;
}

void counter_init(Counter *c, u32 step) {
    struct Counter_ *p = (struct Counter_ *)c;
    p->total = 0;
    p->step = clamp_step(step);
    p->count = 0;
}

void counter_tick(Counter *c) {
    struct Counter_ *p = (struct Counter_ *)c;
    p->total += p->step;
    p->count++;
}

long long counter_total(const Counter *c) {
    return ((const struct Counter_ *)c)->total;
}

int counter_count(const Counter *c) {
    return ((const struct Counter_ *)c)->count;
}
