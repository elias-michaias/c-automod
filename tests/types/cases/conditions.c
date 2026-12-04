int f(const char *p, const char *q, int n, double d, char c, unsigned char u) {
  int r = 0;
  if (p) r = 1;
  if (n) r = 2;
  if (d) r = 3;
  while (p) p = q;
  r = p && q;
  r = !p;
  r = !d;
  r = c ? 1 : 2;
  r = p ? p : q;
  switch (c) { case 1: r = 2; break; default: r = 3; }
  for (; p; ) p = 0;
  do { r++; } while (u);
  return r ? n : d;
}
