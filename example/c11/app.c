#define module app
#define import (counter, geom, mac, math, stats, vec)
#include "module.h"

int run(void) {
  Vec2 a = vec2_make(1, 2);
  Pt p = pt_from_vec(a);
  struct Segment seg;
  Counter c;
  Histo h;
  struct Buf b;
  u32 steps = 2;
  int n;

  b.data[0] = 0;

  seg.a = p;
  seg.b = p;

  counter_init(&c, steps);
  for (n = 0; n < 3; n++)
    counter_tick(&c);

  histo_init(&h, a);
  histo_add(&h, a);
  histo_add(&h, vec2_make(3, 4));

  /* math_f 26 + vec2_dot 5 + pt_manhattan 3 + seg_len1 6
   * + counter_total 6 + counter_count 3 + histo_total 5 = 54
   * + mac_get 5 + add_int 3 + mac_status 0 + b.data[0] 0 = 62 */
  return math_f() + vec2_dot(a, a) + pt_manhattan(p) + seg_len1(&seg) +
         (int)counter_total(&c) + counter_count(&c) + (int)histo_total(&h) +
         mac_get() + add_int(1, 2) + mac_status() + b.data[0] +
         vec2_dot(VEC2_ZERO, a);
}
