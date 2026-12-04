#define module app
#define import (geom, geom_pt)
#include "mod.h"
int app_run(void) { struct point p = {2, 3}; return geom_len(p) + geom_pt_unit(); }
