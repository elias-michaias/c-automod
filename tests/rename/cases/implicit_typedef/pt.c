#define module pt
#include "mod.h"
struct Pt { int x, y; };
Pt make_pt(int x, int y) { Pt p = { x, y }; return p; }
int pt_sum(Pt p) { return p.x + p.y; }
