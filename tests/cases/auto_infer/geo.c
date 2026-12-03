#define module geo
#include "mod.h"

struct pt { int x; int y; };

struct pt mk(int x) {
  struct pt p = { x, x + 1 };
  return p;
}

int sum(int n) {
  auto a = mk(n);
  __auto_type b = a.x + a.y;
  const auto c = 3L;
  auto int k = 2;
  return a.x + b + (int)c + k;
}
