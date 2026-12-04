#define module tpl
#include "mod.h"
// -- private
#define T int
// -- private end

struct box(T) {
  T v;
};

T box_get(T)(const struct box(T) *b) {
  typeof(b->v) x = b->v;
  return x;
}
