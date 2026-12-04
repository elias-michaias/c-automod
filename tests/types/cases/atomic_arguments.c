#include <stdbool.h>
typedef unsigned int u;
int f(int *dst, int expected, int replacement, char c, u o, volatile unsigned char *fl, long *lp) {
  _Bool a = __atomic_compare_exchange_n(dst, &expected, replacement, 0, 5, 5);
  _Bool b = __atomic_compare_exchange_n(dst, &expected, c, 1, o, o);
  _Bool t = __atomic_test_and_set(fl, 2);
  __atomic_clear(fl, o);
  __atomic_store_n(dst, c, 0);
  long old = __atomic_fetch_add(lp, c, __ATOMIC_SEQ_CST);
  __atomic_load(dst, &expected, 0);
  __atomic_exchange_n(dst, o, 3);
  return a + b + t + old;
}
