#define module app
#define import (lib_vec, lib_util)
#include "mod.h"
int app_run(void) {
  lib_vec(int) v = {{0}, 0};
  lib_vec_int_push(&v, 3);
  lib_vec_int_push(&v, 4);
  return lib_vec_int_total(&v) + lib_twice(4);
}
