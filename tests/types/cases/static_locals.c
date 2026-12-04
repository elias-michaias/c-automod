#include <stddef.h>
struct U { int a; };
int f(void) {
  static const struct U *const u = NULL;
  static const int k = 3;
  static const char *const p = NULL;
  return (u != 0) + k + (p != 0);
}
