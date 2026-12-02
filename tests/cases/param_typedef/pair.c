#define module pair
#include "mod.h"
#define template pair, (T: type, U: type)
// -- private
typedef int T;
// -- private
typedef int U;
struct pair(T, U) { T first; U second; };
int pair_sum(T, U)(const struct pair(T, U) *p) { return (int)(p->first + p->second); }
