#define module option
#include "mod.h"
// -- private
#define T int
// -- private end

enum option_tag { OPTION_SOME, OPTION_NONE };

struct option(T) {
  enum option_tag tag;
  T some;
};

struct option(T) option_some(T)(T v) {
  struct option(T) o;
  o.tag = OPTION_SOME;
  o.some = v;
  return o;
}
