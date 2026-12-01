#define HEAD(n) int n(void)
HEAD(two) { return 2; }

int main(void) {
  return two() - 2;
}
