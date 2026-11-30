#define module stats
#define import (counter, vec)
#include "module.h"

/* Counter and Vec2 are used by value, from imported modules */
struct Histo {
    Counter bins[3];
    Vec2 origin;
};

static int bin_of(Vec2 v) {
    return vec2_norm2(v) % 3;
}

void histo_init(Histo *h, Vec2 origin) {
    int i;
    for (i = 0; i < 3; i++)
        counter_init(&h->bins[i], i + 1);
    h->origin = origin;
}

void histo_add(Histo *h, Vec2 v) {
    counter_tick(&h->bins[bin_of(v)]);
}

long long histo_total(const Histo *h) {
    int i;
    long long t = 0;
    for (i = 0; i < 3; i++)
        t += counter_total(&h->bins[i]);
    return t;
}
