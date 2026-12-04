#define module app
#define import (stack)
#define export (stack)
#include "mod.h"

int app_fill(void) {
  stack(int) s = {{0}, 0};
  stack_push(int)(&s, 1);
  stack_push(int)(&s, 2);
  return stack_size(int)(&s);
}
