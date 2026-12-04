#define module app
#define import (vec)
#include "mod.h"

int app_run(int *out) {
  struct vec(int) v = { {0}, 0 };
  vec_push(int)(&v, 4);
  vec_push(int)(&v, 5);
  vec_push(int)(&v, 6);
  auto s = vec_sum_(&v);
  out[0] = s;
  out[1] = vec_last_(&v);
  return 2;
}
