#include <stddef.h>
static const unsigned char t[256] = { ['A'] = 0, ['\n'] = 1, ['\\'] = 2, ['\''] = 3, ['\0'] = 4, ['z'] = 9 };
int f(int *p, int n) {
  int *q = n ? p : 0;
  __builtin_prefetch(p, 1, 3);
  __builtin_prefetch(p);
  return q != 0 ? (int)t[65] : 0;
}
