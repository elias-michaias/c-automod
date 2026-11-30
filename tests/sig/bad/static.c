#define module IntOrd: Ordered
typedef int IntOrd_t;
static int IntOrd_compare(const IntOrd_t *x, const IntOrd_t *y) { return *x - *y; }
