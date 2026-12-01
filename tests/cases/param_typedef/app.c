#define module app
#define import (pair)
#include "mod.h"
int app_run(void) {
  pair(int, int) p = {2, 3};
  return pair_int_int_sum(&p);
}
