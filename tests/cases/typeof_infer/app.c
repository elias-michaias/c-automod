#define module app
#define import (geo, tpl)
#include "mod.h"

int app_run(void) {
  struct box(int) b = { 7 };
  typeof(sum(4)) s = sum(4);
  typeof(box_get(int)(&b)) got = box_get(int)(&b);
  return s + got;
}
