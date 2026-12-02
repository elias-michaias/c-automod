#define module option
#include "mod.h"
#include "types.h" // IWYU pragma: keep
#define template option, (T: type)
#define T int
// -- private end

struct option(T) { int has; T value; };

struct option(T) option_some(T)(T v) {
    struct option(T) o = {1, v};
    return o;
}

struct option(T) option_none(T)(void) {
    struct option(T) o = {0, 0};
    return o;
}
