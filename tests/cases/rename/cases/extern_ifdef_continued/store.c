extern int shared;
extern int never_defined_here(int);
int shared = 3;
#define VERSION 2
#if VERSION > 1
int pick(void) { return shared * 10; }
#else
int pick(void) { return 0; }
#endif
#define BOTH(x) \
  (pick() + (x))
int both(int x) { return BOTH(x); }
