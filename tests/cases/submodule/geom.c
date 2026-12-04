#define module geom
#include "mod.h"
struct point { int x, y; };
int geom_len(struct point p) { return p.x + p.y; }
