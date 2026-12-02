#define module app
#define import (Fold, Scan, Sum, MaxI, Pairs, vec)
#define FoldSum Fold(Sum)
#define FoldMax Fold(MaxI)
#define SumMax Pairs(Sum, MaxI)
#define FoldSumMax Fold(SumMax)
#define ScanSum Scan(Sum)
#include "mod.h"

static int square(Sum_t x) { return x * x; }

int app_run(int *out) {
    int xs[5] = {3, 1, 4, 1, 5};
    SumMax_t pairs[5];
    struct vec(Sum_t) pre;
    struct vec(int) squares;
    SumMax_t total;
    int i;
    for (i = 0; i < 5; i++) {
        pairs[i].first = xs[i];
        pairs[i].second = xs[i];
    }
    out[0] = FoldSum_of(xs, 5);
    out[1] = FoldMax_of(xs, 5);
    total = FoldSumMax_of(pairs, 5);
    out[2] = total.first;
    out[3] = total.second;
    pre = ScanSum_prefix(xs, 5);
    out[4] = pre.len;
    out[5] = pre.items[4];
    squares = vec_map(Sum_t, int)(&pre, square);
    out[6] = FoldSum_of(squares.items, squares.len);
    return 7;
}
