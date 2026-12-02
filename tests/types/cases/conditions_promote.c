int f(char c, unsigned char u, int r) {
  if (c) r = 1;
  while (c) c = 0;
  for (; u; ) u = 0;
  do { r++; } while (c);
  r = c ? 1 : 2;
  switch (u) { default: r = 3; }
  return c && u;
}
