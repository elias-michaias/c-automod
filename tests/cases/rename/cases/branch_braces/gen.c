#ifdef USE_A
int pick(int x) {
  if (x) {
#else
int pick(int x) {
  if (!x) {
#endif
    return 1;
  }
  return 2;
}

int first(int x) {
#ifdef USE_A
  if (x) {
#else
  (void)x;
#endif
  return 1;
#ifdef USE_A
  }
#endif
}

int after(void) { return pick(0) + first(0) - 2; }

int main(void) { return after(); }
