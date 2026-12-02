#define module option
#include "mod.h"
#define template option, (T : type)

// -- private
typedef int T;

// -- private
typedef int U;

struct option(T) {
  int has;
  T value;
};

option(U) option_map(T, U)(const option(T) * src, U (*f)(T)) {
  option(U) out = {0, 0};
  if (src->has) {
    out.has = 1;
    out.value = f(src->value);
  }
  return out;
}

option(T) option_some(T)(void) {
  option(T) out = {0};
  return out;
}

T option_get(T)(option(T) * o) { return o->value; }
