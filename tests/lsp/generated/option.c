#define module option
#include "mod.h"
#define template option, (T: type)
// -- private
#define T int
#define U int
struct option(T) { int has; T value; };
struct option(T) option_none(T)(void) { struct option(T) o = {0, 0}; return o; }
option(U) option_map(T, U)(const option(T) *src, U (*f)(T)) {
  option(U) out = {0, 0};
  if (src->has) { out.has = 1; out.value = f(src->value); }
  return out;
}
#undef U
