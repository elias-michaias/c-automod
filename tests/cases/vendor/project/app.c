#define module app
#define import (lib_vec, lib_util)
#include "mod.h"
int app_run(void) {
  lib_vec(int) v = {{0}, 0};
  lib_vec_push_int(&v, 3);
  lib_vec_push_int(&v, 4);
  return lib_vec_total_int(&v) + lib_twice(4);
}
