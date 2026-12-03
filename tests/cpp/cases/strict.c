#include <stdlib.h>
#include <assert.h>
#include <stdint.h>

#define SIZE(x) ((int) sizeof (x))

int strict_value(const char *s, int64_t n)
{
  int len = SIZE(s);
  assert(s != NULL);
  assert(len > 0 && n >= 0);
  return len + (int) strtol(s, NULL, 10) + (int) n;
}
