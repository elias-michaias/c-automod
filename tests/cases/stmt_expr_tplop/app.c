#define module app
#define import (tpl)
#include "mod.h"

int app_run(void) {
  struct box(int) b = { 7 };
  return box_mix(int)(&b, 3);
}
