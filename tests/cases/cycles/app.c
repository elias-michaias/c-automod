#define module app
#define import (ring, spoke)
#include "mod.h"
int app_run(void) { struct ring(int) r = {1, 0}; struct spoke(int) s = {5, 0}; return ring_v(int)(&r) + spoke_w(int)(&s); }
