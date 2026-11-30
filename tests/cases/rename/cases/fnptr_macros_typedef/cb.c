#define CAP 8
#define SQ(x) ((x) * (x))
#define CAP_PLUS(x) (CAP + (x))
#ifdef CAP
int has_cap = CAP;
#endif
#if defined(SQ)
int has_sq = SQ(3);
#endif
typedef int (*cb_t)(int);
static int twice_impl(int x) { return 2 * x; }
int twice(int x) { return twice_impl(x); }
int apply(cb_t f, int v) { return f(v); }
int run_cb(void) { return apply(twice, CAP_PLUS(1)) + has_sq + has_cap; }
