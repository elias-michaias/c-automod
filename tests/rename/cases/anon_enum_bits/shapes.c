typedef struct { int x, y; } Point;
enum { A = 1, B = A + 1, C = B * 2 };
struct flags { unsigned len : 3; unsigned cap : 2; int (*cb)(int cb_arg); };
int len(Point p) { return p.x + p.y; }
int cb(int v) { return v + 1; }
int table[C] = { [A] = 5, [B] = 7 };
#define SCALE(len) ((len) * 2)
#define USE_LEN len
int run_shapes(void) {
  struct flags f = { 2, 1, cb };
  Point p = { 1, 2 };
  return len(p) + f.cb(f.len) + SCALE(3) + USE_LEN(p) + table[B] + C;
}
