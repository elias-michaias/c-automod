#define module vec
#include "mod.h" // IWYU pragma: keep
#define template vec, (T: type)
#define T int   /* for the editor only: every instance replaces T */
// -- private end
struct vec(T) { T items[4]; int len; };

int vec_join(T)(struct vec(T) *a, struct vec(T) *b) { return a->len + b->len; }
