enum mode { FAST, SLOW };
int done(int x) { return x; }
int pick(int m) {
  int r = 0;
  switch (m) {
  case FAST: r = 1; break;
  case SLOW: r = 2; break;
  default: goto done;
  }
  r = m == FAST ? FAST : SLOW;
done:
  return r + done(1);
}
int run_flow(void) { return pick(FAST) + pick(SLOW) * 10 + pick(9) * 100; }
