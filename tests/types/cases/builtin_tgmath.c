#include <math.h>
int f(double d, float g) {
  return isnan(d) + __builtin_isinf(g) + isfinite(d);
}
