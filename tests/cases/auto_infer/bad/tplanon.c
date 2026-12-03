#define module tplanon
#include "mod.h"
// -- private
#define T int
// -- private end

struct cell(T) {
  T v;
};

T cell_get(T)(const struct cell(T) *c) {
  struct { T a; } s = { c->v };
  auto q = s;
  return q.a;
}
