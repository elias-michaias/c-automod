#include <stdio.h>
#define module app
#define import (geo, tpl)
#include "mod.h"

int main(void) {
  struct box(int) b = { 7 };
  printf("%d %d\n", sum(4), box_get(int)(&b));
  return 0;
}
