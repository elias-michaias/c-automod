#include <stddef.h>
struct s { int a; };
void g(int *p);
int f(int n, struct s x, struct s y) {
  n ? g(&n) : (void)0;
  struct s z = n ? x : y;
  (void)(n ? (void)0 : ((void)n));
  return z.a;
}
