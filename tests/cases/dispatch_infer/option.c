#define module option
#include "mod.h"
#define template option, (T: type)
#define T int   /* for the editor only: every instance replaces T */
// -- private end
struct option(T) { int has; T value; };

option(U) option_map(T, U)(const option(T) *src, U (*f)(T)) {
  option(U) out = {0, 0};
  if (src->has) {
    out.has = 1;
    out.value = f(src->value);
  }
  return out;
}
