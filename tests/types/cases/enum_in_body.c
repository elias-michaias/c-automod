int f(void) {
  enum { A = 0, B = 1, C = A + 5, D };
  enum { E = sizeof(long) + (int)3 };
  return A + B + C + D + E;
}
