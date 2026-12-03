#include <stdio.h>
#define module app
#define import (tpl, pair, option, assoc)
#include "mod.h"

int app_run(void) {
  struct box(int) b = { 7 };
  pair(int) p = { 3, 4 };
  struct option(int) o = option_some(int)(5);
  cell(int, float) c = { 1.5f, 2 };
  return box_get(int)(&b) + pair_sum(int)(&p) + o.some + c.key;
}
