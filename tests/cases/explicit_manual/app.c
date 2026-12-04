// clang-format off
#define module app
#define import (option)
#include "mod.h"
static int twice(int x) { return 2 * x; }
static float half(int x) { return x / 2.0f; }
int app_run(void) {
  option(int) a = {1, 7};
  option(int) b = option_map(int, int)(&a, twice);
  option(float) c = option_map(int, float)(&a, half);
  option(long) b2 = option_some(long)();
  float foo = option_get(float)(&c);
  return b.value + (int)c.value + b2.has + (int)foo;
}
