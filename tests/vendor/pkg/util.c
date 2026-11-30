#define module util
#include "mod.h"
#define DEFINE_ADD(T) T add_##T(T x, T y) { return x + y; }
DEFINE_ADD(int)
int twice(int x) { return add_int(x, x); }
