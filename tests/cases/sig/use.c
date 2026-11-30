#define module use
#define import (box)
#include "mod.h"
int use_f(void) { box(int) b = {{0}, 0}; return b.len; }
