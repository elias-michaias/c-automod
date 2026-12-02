#define module vec
#include "mod.h"
// -- private
typedef int T;
#define template vec, (T: type)
struct vec(T) { T items[8]; int len; };
int vec_push(T)(vec(T) *v, T x) { if (v->len == 8) return 0; v->items[v->len++] = x; return 1; }
int vec_len(T)(const vec(T) *v) { return v->len; }
int vec_banner(void) { return 42; }
