#define module vec
#include "mod.h"
// -- private
#define T int
struct vec(T) { T items[8]; int len; };
struct vec(T) vec_new(T, U)(void) { struct vec(T) v = {{0}, 0}; return v; }
