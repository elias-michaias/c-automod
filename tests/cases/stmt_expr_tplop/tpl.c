#define module tpl
#include "mod.h"
// -- private
#define T int
// -- private end

struct box(T) {
  T v;
};

T box_mix(T)(const struct box(T) *b, T k) {
  T x = b->v + ({ T y = k; y * 2; });
  T z = k > 0 && ({ T w = k; w > 2; });
  return x + z;
}
