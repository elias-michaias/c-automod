#define module geo
#include "mod.h"

struct pt { int x; int y; };
const long limit = 9;
typeof(limit) gbase = 1;

struct pt mk(int x) {
  struct pt p = { x, x + 1 };
  return p;
}

int sum(int n) {
  struct pt a = mk(n);
  typeof(a) b = a;
  __typeof__(a.x + a.y) s = b.x + b.y;
  typeof(limit) c = 3;
  typeof_unqual(limit) d = 2;
  typeof(int *) q = 0;
  int *r = (__typeof__(q)) 0;
  return s + c + d + (int)sizeof(typeof(a)) - n + (q == r) + gbase;
}
