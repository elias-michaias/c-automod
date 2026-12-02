#define module bad
#define import (vec::push, math::{add})
#include "mod.h"
int bad_run(void) { struct vec v = {0}; return pop(&v) + sub(1, 1); }
