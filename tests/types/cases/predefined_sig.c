struct s { int a; };
static const char *h(int a, const char *b, struct s *c, unsigned long long z, double d[2]) {
  const char *x = __PRETTY_FUNCTION__;
  const char *y = __func__;
  return x + y[0] + a + (int)z + (int)d[0] + c->a + b[0];
}
void k(void);
void k(void) { const char *q = __PRETTY_FUNCTION__; (void)q; }
