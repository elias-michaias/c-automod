int f(int a, unsigned char b, double d, char c, unsigned short s, long q) {
  int n = 0;
  n += b;
  n <<= 2;
  d *= n;
  c += 1;
  b |= 3;
  s <<= b;
  q -= a;
  n >>= q;
  return n;
}
