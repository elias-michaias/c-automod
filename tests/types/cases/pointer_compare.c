#include <stddef.h>
int f(char *a, const char *b, const void *cv, void *v, const char *s, struct { int x; } *t, int n) {
  int r = 0;
  r += a < b;
  r += b == a;
  r += cv == v;
  r += v != cv;
  r += (void *)0 == s;
  r += (const void *)0 == a;
  r += a == NULL;
  return r ? (n ? a : NULL) == NULL : 0;
}
