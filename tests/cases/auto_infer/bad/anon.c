#define module anon
#include "mod.h"

int f(void) {
  struct { int a; } s = { 1 };
  auto q = s;
  return q.a;
}
