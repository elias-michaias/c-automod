#include <stddef.h>
struct s { int a; struct { long z; } in; int arr[3]; };
unsigned long f(unsigned long x, int n) {
  __builtin_assume(n > 0);
  unsigned long y = __builtin_bswap64(x) + __builtin_bswap32((unsigned)n);
  unsigned z = __builtin_bswap16(1);
  size_t o = __builtin_offsetof(struct s, in.z) + __builtin_offsetof(struct s, arr[1]);
  return y + z + o + __builtin_clz(x) + __builtin_popcountll(x) + __builtin_ctz(n);
}
