#define module spoke
#define import (ring)
#include "mod.h"
#define template spoke, (T: type)
#define T int
// -- private end
struct spoke(T) { T w; struct ring(T) *back; };
int spoke_w(T)(const struct spoke(T) *s) { return s->w; }
