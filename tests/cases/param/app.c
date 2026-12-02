// clang-format off
#include "types.h" // IWYU pragma: keep
#define module app
#define import (vec, foo)
#include "mod.h"

int app_run(void) {
  __auto_type a = do_foo();
  vec(cstr) b = {{0}, 0};
  vec_push(float)(&a, 1);
  vec_push(float)(&a, 2);
  vec_push(cstr)(&b, "x");
  return vec_size(float)(&a) + vec_size(cstr)(&b);
}
