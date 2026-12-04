#define module arr
#include "mod.h"

int f(void) {
  int a[3] = { 1, 2, 3 };
  typeof(a) b;
  return b[0];
}
