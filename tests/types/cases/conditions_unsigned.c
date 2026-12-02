int f(char c, unsigned char u, double d, const char *p, int r) {
  r = !c;
  r = c && d;
  r = d || u;
  r = !u + !d;
  r = c ? d : u;
  switch (c) { case 'a': r = 1; }
  return r;
}
