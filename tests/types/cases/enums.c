enum K { KA, KB, KC };
enum S { SN = -1, SP = 1 };
int f(enum K k, enum S s, unsigned char u, int n) {
  int r = 0;
  if (k == KA) r = 1;
  if (k == n) r = 2;
  if (s == SP) r = 3;
  if (k == s) r = 4;
  switch (k) { case KA: r = 5; }
  r = k ? 1 : 2;
  r = k + u;
  r = s * 2;
  r = k < s;
  return r;
}
