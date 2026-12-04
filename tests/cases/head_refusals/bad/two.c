#define module two
#include "mod.h"

// -- private
#define T int
// -- private
#define U float

struct two(T) { T a; };
struct other(U) { U b; };
typedef struct two(T) two(T);
typedef struct other(U) other(U);

int two_mix(T)(struct two(T) *a, struct other(U) *b) { return a->a + (int)b->b; }
