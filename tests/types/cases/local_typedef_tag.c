int f(void) {
  typedef struct { int a; } S;
  S s = {1};
  S *p = &s;
  return p->a;
}
