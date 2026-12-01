#define module box
#include "mod.h"
// -- private
typedef int T;
// -- private
typedef int U;
#define template box, (T: type)
struct box(T) { T value; };
U box_get(U)(const box(U) *b) { return (U)b->value; }
