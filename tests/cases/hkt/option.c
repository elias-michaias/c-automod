#define module option
#include "mod.h"
#define template option, (T: type)

// -- private
#define T int

struct option(T) { int some; T value; };

struct option(T) option_some(T)(T v) { struct option(T) o = {1, v}; return o; }
struct option(T) option_none(T)(void) { struct option(T) o = {0, 0}; return o; }
