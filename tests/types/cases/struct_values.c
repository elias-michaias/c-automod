struct V { float x, y; };
struct R { struct V a; struct V b; int n; };
int f(struct V *pts, struct V q) {
  struct V c[2] = { pts[0], pts[1] };
  struct V d[2] = { q, {1, 2} };
  struct R r = { q, 3, 4.0f };
  struct R rr = { q, q, 5 };
  struct R rs[2] = { {1, 2, 3, 4}, q, 7, 8, 9 };
  return (int)(c[0].x + d[0].y + r.n + rr.a.x + rs[0].b.y);
}
