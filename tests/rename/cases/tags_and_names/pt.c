struct Pt { int x, y; };
typedef struct Pt Point;
int Pt(int x) { return x * 3; }
Point make(int x, int y) { Point p = { x, y }; return p; }
int sum(Point p) { return p.x + p.y + Pt(0); }
int run(void) { return sum(make(2, 3)) + Pt(1); }
