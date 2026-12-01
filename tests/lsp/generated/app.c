#define module app
#define import (option)
#include "mod.h"
static int twice(int x) { return 2 * x; }
int app_run(void) {
  option(int) a = option_none(int)();
  option(int) b = option_map(int)(&a, twice);
  option_int copy = a;
  return option_map_int(&b, twice).has + copy.has;
}
