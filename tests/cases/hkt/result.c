#define module result
#include "mod.h"
#define template result, (T: type)

// -- private
#define T int

struct result(T) { int ok; T value; };

struct result(T) result_ok(T)(T v) { struct result(T) r = {1, v}; return r; }
struct result(T) result_err(T)(void) { struct result(T) r = {0, 0}; return r; }
