#define module app
#define import (vec)
#include "mod.h"
int app_run(void) {
  vec(int) v = {{0}, 0};
  vec_push_int(&v, 3);
  vec_push_int(&v, 4);
  return vec_size_int(&v);
}
