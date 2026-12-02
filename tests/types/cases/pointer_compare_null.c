#include <stddef.h>
int f(char *a, const char *b, const void *cv, void *v, const char *s) {
  int r = 0;
  r += b < a;
  r += v == cv;
  r += (void *)0 == s;
  r += s == (void *)0;
  r += a == NULL;
  r += v == a;
  r += a == v;
  return r;
}
