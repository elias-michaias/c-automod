#define module geom
#include "mod.h"

struct Pt {
  int x, y;
};

int geom_dist2(struct Pt a, struct Pt b) {
  int dx = a.x - b.x, dy = a.y - b.y;
  return dx * dx + dy * dy;
}
