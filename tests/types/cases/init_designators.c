struct p { int a; long b; char c[4]; };
struct q { double x; struct p in; struct p arr[2]; };
union u { int i; char c[8]; };
int g(int n, char ch) {
  struct p a = {.a = 1, .c = {1}};
  struct p b = {1, 2, {3, 4, 5, 6}};
  struct q c = {1, {2, 3, "ab"}, {{1}, {2, 3}}};
  int m[2][2] = {1, 2, 3};
  int arr[] = {[2] = 5, 7};
  char s[2][4] = {"ab", "cd"};
  union u un = {.c = {1, 2}};
  union u un2 = {3};
  int *ip = (int[]){1, 2, n};
  struct p *pp = &(struct p){.b = n};
  struct q qq[2] = {1, {2}};
  double dd[3] = {n, ch};
  return a.a + b.a + c.in.a + m[1][0] + arr[2] + s[0][1] + un.i + un2.i + ip[0] + pp->a + (int)dd[0] + qq[0].in.b;
}
