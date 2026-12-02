int f(int n, long *q) {
  int r = n;
  __asm__ volatile ("nop" : "=r"(r) : "r"(n), "m"(*q) : "memory");
  __asm__ ("pause");
  __asm__ __volatile__ ("" : : "r"(q[0]) : );
  return r;
}
