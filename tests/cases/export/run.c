#define module run
#define import (app, shapes, report)
#include "mod.h"
#include <stdio.h>

int main(void) {
  struct Seg s = {{3, 4}, {6, 8}};
  stack(int) t = {{0}, 0};
  stack_push(int)(&t, 5);
  printf("%d %d %d %d\n", shapes_len2(&s), report_far(&s, 20), app_fill(), stack_size(int)(&t));
  return 0;
}
