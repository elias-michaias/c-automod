// clang-format off
#define module IntOrd: Ordered
typedef int IntOrd_t;
int IntOrd_compare(const IntOrd_t *x, const IntOrd_t *y) { return *x < *y ? -1 : *x > *y; }
