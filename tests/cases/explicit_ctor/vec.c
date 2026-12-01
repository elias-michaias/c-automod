#define template vec, (T : type)
#include "mod.h"

// -- private
typedef int T;

struct vec(T) {
  T items[8];
  int len;
};

struct vec(T) vec_new(T)(void) {
  struct vec(T) v = {{0}, 0};
  return v;
}

int vec_len(const struct vec(T) * v) { return v->len; }
