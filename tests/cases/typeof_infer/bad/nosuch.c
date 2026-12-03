#define module nosuch
#include "mod.h"

int f(void) {
  typeof(missing(3)) z = 0;
  return z;
}
