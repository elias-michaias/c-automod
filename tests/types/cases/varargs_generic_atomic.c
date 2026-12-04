#include <stdarg.h>
#include <stdatomic.h>
int va(int n, ...) {
  va_list ap;
  va_start(ap, n);
  int x = va_arg(ap, int);
  va_end(ap);
  return x;
}
int gen(int n) {
  const wchar_t *w = L"ab";
  int r = _Generic(n, int: 1, default: 2);
  int a = 0;
  __atomic_fetch_add(&a, 1, __ATOMIC_SEQ_CST);
  atomic_int ai = 0;
  int v = atomic_load(&ai);
  __attribute__((fallthrough));
  return r + v + (int)w[0] + a;
}
