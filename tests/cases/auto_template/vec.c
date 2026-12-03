#define module vec
#include "mod.h"
// -- private
#define T int
// -- private end

struct vec(T) {
  T items[8];
  int len;
};

void vec_push(T)(struct vec(T) *v, T x) {
  v->items[v->len++] = x;
}

T vec_get(T)(const struct vec(T) *v, int i) {
  return v->items[i];
}

T vec_sum(T)(const struct vec(T) *v) {
  auto total = vec_get(T)(v, 0);
  int i;
  for (i = 1; i < v->len; i++)
    total += vec_get(T)(v, i);
  return total;
}

T vec_last(T)(const struct vec(T) *v) {
  auto last = vec_get(T)(v, v->len - 1);
  return last;
}
