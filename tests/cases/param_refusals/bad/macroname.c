#define module macroname
#include "mod.h"
// -- private
#define T int
struct macroname(T) { T x; };
#define other 1
int macroname_f(T x) { return x + other; }
