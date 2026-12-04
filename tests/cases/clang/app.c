#define module app
#define import (vec, Set, IntOrd)
#include "mod.h"
#define IntSet Set(IntOrd)
int app_run(void) {
  vec(int) a = {{0}, 0};
  IntSet_t s = 0;
  IntSet_insert(&s, 3);
  vec_push_int(&a, 1);
  return vec_size_int(&a) + IntSet_size(&s);
}
