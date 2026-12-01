#define template result, (T: type)
#include "mod.h"

// -- private
#define T int

struct result { int ok; T value; };

struct result result_ok(T v) { struct result r = {1, v}; return r; }
struct result result_err(void) { struct result r = {0, 0}; return r; }
