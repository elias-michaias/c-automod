#define module ring
#define import (spoke)
#include "mod.h"
#define template ring, (T: type)
#define T int
// -- private end
struct ring(T) { T v; struct spoke(T) *next; };
int ring_v(T)(const struct ring(T) *r) { return r->v; }
