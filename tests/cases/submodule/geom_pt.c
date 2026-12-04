#define module geom_pt
#define import (geom)
#include "mod.h"
int geom_pt_origin(void) { struct point p = {0, 0}; return geom_len(p); }
int geom_pt_unit(void) { struct point p = {1, 0}; return geom_len(p); }
