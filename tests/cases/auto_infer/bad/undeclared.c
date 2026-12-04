#define module undeclared
#include "mod.h"

int f(void) {
  auto z = nosuch(3);
  return z;
}
