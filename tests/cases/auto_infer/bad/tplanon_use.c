#define module tplanon_use
#define import (tplanon)
#include "mod.h"

int use(void) {
  struct cell(int) c = { 1 };
  return cell_get(int)(&c);
}
