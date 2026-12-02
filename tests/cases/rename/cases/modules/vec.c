#define module vec
#include "mod.h"
#define template vec, (T: type)
// -- private
#define T int

struct vec(T) { T items[8]; int len; };
int vec_push(T)(struct vec(T) *v, T x) {
  if (v->len == 8) return 0;
  v->items[v->len++] = x;
  return 1;
}
int vec_size(T)(const struct vec(T) *v) { return v->len; }
