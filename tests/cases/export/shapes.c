#define module shapes
#define import (geom)
#define export (geom)
#include "mod.h"

struct Seg {
  struct Pt a, b;
};

int shapes_len2(const struct Seg *s) { return geom_dist2(s->a, s->b); }
