#define template pair, (T: type, U: type)
#include "mod.h"
// -- private
typedef int T;
// -- private
typedef int U;
struct pair(T, U) { T first; U second; };
int pair_sum(const struct pair(T, U) *p) { return (int)(p->first + p->second); }
