#define module clash
#include "mod.h"

// -- private
#define T int

// -- private
#define U int

struct tag(T) { T a; };
struct tag(U, T) { U a; T b; };
