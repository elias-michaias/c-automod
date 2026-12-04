#define module app
#define import (option)
#include "mod.h"

static int twice(int x) { return 2 * x; }
static float half(int x) { return x / 2.0f; }

int app_run(void) {
  option(int) a = {1, 7};
  __auto_type b = option_map_(&a, twice);
  __auto_type c = option_map_(&a, half);
  return b.value + (int)c.value;
}
