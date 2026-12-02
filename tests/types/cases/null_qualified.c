#include <stddef.h>
struct U { int a; };
int f(char c, long l) {
  const int x = 1;
  const int y = c;
  const char *const p = NULL;
  int *const q = NULL;
  const struct U *const u = NULL;
  const long z = l;
  const double d = c;
  return x + y + (p != 0) + (q != 0) + (u != 0) + (int)z + (int)d;
}
