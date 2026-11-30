#define module geom
#define import (vec)
#include "module.h"

/* Pt is defined in geom_pt.c, another file of this module, and is used by value
 * here */
struct Segment {
  Pt a;
  Pt b;
};

int seg_len1(const struct Segment *s) {
  return pt_manhattan(s->a) + pt_manhattan(s->b);
}
