struct s { const char *b; unsigned long o; int i; };
const char *f(struct s *p, int k, unsigned long u, char c) {
  const char *x = p->b + k;
  x = p->b + u;
  x = k + p->b;
  x = p->b + c;
  return x + p->o;
}
