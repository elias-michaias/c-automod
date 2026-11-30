#define module app
#define import (vec)
#include "mod.h"
int app_run(void) {
  vec(int) v = {{0}, 0};
  vec_push(&v, 3);
  vec_push(&v, 4);
  return vec_total(v);
}
