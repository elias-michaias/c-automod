struct p { int a; int b; int c; unsigned char d[3]; };
struct q { double x; struct p in; };
void g(void) {
  unsigned char nb[4] = {0};
  struct p q1 = {0, 0, 0, {0, 0, 0}};
  struct p r = {1};
  int arr[4] = {1, 2};
  double dd = 2;
  unsigned char s[] = {7, 8, 9};
  char str[8] = "abc";
  char *names[] = {"x", "yy"};
  struct q qq = {1, {2, 3, 4, {1}}};
  const struct p cp = {5};
  int m[2][2] = {{1, 2}, {3}};
  struct p ar[2] = {{1}, {2, 3}};
  double neg = -1;
  unsigned char c = 300;
  return;
}
