#define template option, (T: type)
#include "mod.h"

// -- private
#define T int

struct option { int some; T value; };

struct option option_some(T v) { struct option o = {1, v}; return o; }
struct option option_none(void) { struct option o = {0, 0}; return o; }
