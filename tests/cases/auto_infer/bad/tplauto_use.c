#define module tplauto_use
#define import (tplauto)
#include "mod.h"

int use(void) {
  struct cell(int) c = { 1 };
  return cell_get(int)(&c);
}
