#define module option
#include "mod.h"

// -- private
#define T int

// -- private
#define U int

enum option_tag { OPTION_SOME, OPTION_NONE };

#define template option, (T : type)
struct option(T) {
  enum option_tag tag;
  union {
    T some;
  } as;
};

option(T) option_some(T)(T v) {
  struct option(T) o;
  o.tag = OPTION_SOME;
  o.as.some = v;
  return o;
}

option(T) option_none(T)(void) {
  struct option(T) o;
  o.tag = OPTION_NONE;
  return o;
}

T option_unwrap_or(T)(const option(T) * o, T fallback) {
  return o->tag == OPTION_SOME ? o->as.some : fallback;
}

option(U) option_map(T, U)(const option(T) * o, U (*f)(T)) {
  struct option(U) r;
  r.tag = OPTION_NONE;
  if (o->tag == OPTION_SOME) {
    r.tag = OPTION_SOME;
    r.as.some = f(o->as.some);
  }
  return r;
}
