int f(int n) {
  static void *tab[2] = { &&a, &&b };
  int r = 0;
  goto *tab[n];
a:
  r = 1;
b:
  return r;
}
