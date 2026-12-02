#define module noname
#include "mod.h"

// -- private
#define T int

struct noname(T) { T x; };
typedef struct noname(T) noname(T);

int helper(T x) { return x; }
