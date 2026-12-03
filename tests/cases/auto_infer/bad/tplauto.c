#define module tplauto
#include "mod.h"
// -- private
#define T int
// -- private end

struct cell(T) {
  T v;
};

T cell_get(T)(const struct cell(T) *c) {
  auto x = c->v;
  return x;
}
