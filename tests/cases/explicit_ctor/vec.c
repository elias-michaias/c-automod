#define module vec
#include "mod.h"
#define template vec, (T : type)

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

int vec_len(T)(const struct vec(T) * v) { return v->len; }
