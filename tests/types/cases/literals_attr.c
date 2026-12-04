#include <stddef.h>
int f(int n, char c, const char *s) {
  int b = 0b1011;
  long q = 0B1111111111111111111111111111111111;
  const wchar_t *w = L"xy";
  int l = L'q' + c;
  unsigned u = 0b1u;
  __attribute__((fallthrough));
  switch (n) { case 1: b++; __attribute__((fallthrough)); default: b--; }
  return b + (int)q + w[0] + l + (int)u + s[0];
}
