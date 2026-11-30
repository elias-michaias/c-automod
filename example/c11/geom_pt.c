#define module geom
#define import (vec)
#define fileid geom_pt_c
#include "module.h"

struct Pt {
  int x;
  int y;
};

struct PtNode {
  PtNode *next;
  Pt pt;
};

Pt pt_from_vec(Vec2 v) {
  Pt p;
  p.x = v.x;
  p.y = v.y;
  return p;
}

int pt_manhattan(Pt p) {
  return (p.x < 0 ? -p.x : p.x) + (p.y < 0 ? -p.y : p.y);
}

int pt_manhattan_p(const Pt *p) { return pt_manhattan(*p); }
