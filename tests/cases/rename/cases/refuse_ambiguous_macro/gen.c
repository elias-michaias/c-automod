#if 1
#define MAKE(n) int n(void) { return 1; }
#else
#define MAKE(n) int n(void) { return 2; }
#endif
MAKE(one)
