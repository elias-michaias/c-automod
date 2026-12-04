#include <stddef.h>
typedef int T1;
struct s { int a; long b; char c[4]; };
int f(int n, long m, char c) {
  _Static_assert(sizeof(int) == 4, "int");
  typedef unsigned U;
  U u = 3;
  __extension__ typedef int TT;
  TT t = 1;
  long e = __builtin_expect(n > 0, 1);
  int *p = (int[]){1, 2};
  struct s sv = {.a = 1, .c = {1}};
  struct s sw = {1, 2, {3, 4, 5, 6}};
  int arr[2][2] = {1, 2, 3, 4};
  return (int)e + u + t + (int)m + (int)sizeof(struct s) + c + p[0] + sv.a + sw.a + arr[0][1] + (int)__builtin_offsetof(struct s, b);
}
