#define module app
#define import (vec::push, math::{add}, gfx::*)
#include "mod.h"
int app_run(void) { struct vec v = {0}; return push(&v, 3) + add(1, 2) + draw(1) + render(0); }
