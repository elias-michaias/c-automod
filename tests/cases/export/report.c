#define module report
#define import (shapes)
#include "mod.h"

int report_far(const struct Seg *s, int limit) {
  struct Pt origin = {0, 0};
  return geom_dist2(origin, s->a) > limit;
}
