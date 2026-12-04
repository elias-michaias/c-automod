#define module tpl
#include "mod.h"
// -- private
#define T int
// -- private end

struct box(T) {
  T v;
};

T box_twice(T)(const struct box(T) *b) {
  T x = ({ T y = b->v; y + y; });
  return x;
}
