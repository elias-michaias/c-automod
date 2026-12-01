#define template vec, (T: type)
#include "mod.h"
// -- private
#define T int

struct vec { T items[8]; int len; };
int vec_push(struct vec *v, T x) {
  if (v->len == 8) return 0;
  v->items[v->len++] = x;
  return 1;
}
int vec_size(const struct vec *v) { return v->len; }
