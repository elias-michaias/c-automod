#define module wrap
#define import (pick)
#include "mod.h"
#define template wrap, (T: type)
#define T int
// -- private end

/* a body that needs pick(T), which needs option(T) in its own body: the second round finds it */
int wrap_go(T)(T x) {
    return pick_has_(x);
}
