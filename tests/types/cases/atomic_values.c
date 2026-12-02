#include <stdatomic.h>
int f(atomic_int *p, int n) {
  atomic_int ai = 0;
  int v = ai;
  ai = n;
  v = *p;
  *p = 3;
  return v + ai;
}
