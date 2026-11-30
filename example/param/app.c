#define module app
#define import (vec)
#define instance (vec(int), vec(const char *))
#include "mod.h"

int app_run(void) {
  struct vec_int a = {{0}, 0};
  struct vec_const_char_ptr b = {{0}, 0};
  vec_int_push(&a, 1);
  vec_int_push(&a, 2);
  vec_const_char_ptr_push(&b, "x");
  return vec_int_size(&a) + vec_const_char_ptr_size(&b);
}
