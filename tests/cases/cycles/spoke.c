#define module spoke
#define import (ring)
#include "mod.h"
// -- private
#define T int
// -- private end
struct spoke(T) { T w; struct ring(T) *back; };
int spoke_w(T)(const struct spoke(T) *s) { return s->w; }
